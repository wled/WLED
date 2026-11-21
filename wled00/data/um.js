/*
 * WLED main web UI extension API, version 1.
 *
 * Usermods contribute .js/.css/.htm files to the main UI through the "ui" section of
 * their cdata.json manifest.  tools/cdata.js bundles those files into this page at
 * build time -- minified and gzipped with everything else, no extra round trip -- and
 * wraps each contributed script as
 *
 *     WLED.module("<id>", function(WLED) { ...the file's contents... });
 *
 * The object handed to the factory is a per-module facade: slots, templates and event
 * handlers are all tagged with the module id, so two usermods cannot collide, and every
 * callback is guarded so a throwing module cannot take the rest of the UI down with it.
 *
 * Nothing here runs unless a module registers, and index.js's hooks are no-ops when no
 * module has subscribed.
 *
 * Module author's guide:
 * https://kno.wled.ge/advanced/custom-features/#extending-the-main-web-ui
 */

var WLED = (function () {
	var d = document;
	var API_VERSION = 1;

	var pending = [];    // module factories queued until the document has been parsed
	var started = false; // have the queued factories been run yet?
	var mods    = [];    // facades of modules that registered successfully
	var hooks   = {};    // event name -> [{ui, cb}]
	var msgs    = {};    // WebSocket message key -> [{ui, cb}]
	var info    = {};    // most recent /json/info
	var state   = {};    // most recent /json/state

	// Static slots: one element per module, appended to a host that the core owns.
	// `volatile` marks a host that the core rebuilds from scratch (populateInfo() replaces
	// the whole info table), so those elements are re-attached after every rebuild --
	// appendChild moves an existing node, so re-attaching is idempotent and preserves any
	// state the module put in it.
	var SLOTS = {
		info:     { host: function () { return gId('kv').querySelector('table'); }, tag: 'tbody', volatile: true },
		buttons:  { host: function () { return gId('btns'); },                      tag: 'div' },
		colors:   { host: function () { return gId('Colors'); },                    tag: 'div' },
		effects:  { host: function () { return gId('Effects'); },                   tag: 'div' },
		segments: { host: function () { return gId('Segments'); },                  tag: 'div' },
		presets:  { host: function () { return gId('Presets'); },                   tag: 'div' }
	};

	// Repeating slots: one element per module *per item*, re-inserted into freshly rendered
	// host markup.  Because the element itself is cached and reused, anything the module put
	// in it -- an expanded/collapsed class, a scroll position, a focused input -- survives the
	// core re-rendering the surrounding markup.
	var REPEATS = {
		segment: {
			key:    function (seg) { return seg.id; },
			host:   function (seg) { return gId('seg' + seg.id + 'in'); },
			before: function (host) { return host.querySelector('.del'); } // above the repeat/delete row
		}
	};

	var slotEls   = {};  // "slot module" -> Element
	var repeatEls = {};  // "slot module key" -> Element
	var repeatCbs = {};  // slot -> [{ui, cb}]

	function warn(msg)      { console.warn('WLED UI: ' + msg); }
	// Fill a cell with either text or a caller-built node.  Nothing in this API takes a
	// string of markup: markup comes from a module's templates, so device-supplied text
	// cannot become HTML by accident.
	function cell(td, v)    { if (v == null) return; td.appendChild(v.nodeType ? v : d.createTextNode(v)); }
	function esc(s)         { return String(s).replace(/[&<>"']/g, function (c) { return {'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]; }); }
	// Every entry point from a module is wrapped: a usermod bug must not abort the core
	// render loop it was called from (an uncaught throw out of readState() would leave the
	// UI half-updated and send requestJson() into its retry storm).
	function guard(ui, what, fn) {
		try { return fn(); }
		catch (e) { console.error('WLED UI: module "' + ui.id + '" failed in ' + what, e); }
	}

	function makeFacade(id) {
		var ui = {
			id: id,
			v: API_VERSION,

			// --- data ------------------------------------------------------------------
			// Latest payloads, also handed to the 'info'/'state' callbacks.  Read-only by
			// convention; mutating them will confuse the core.
			get info()  { return info; },
			get state() { return state; },
			// True once the device has asked for the stripped-down UI, which hides the tab
			// bar and folds every panel into the Colors tab.  Only meaningful from the
			// 'info' event onwards, since that is when the core learns of it.
			get simplified() { return simplifiedUI; },

			// --- lifecycle -------------------------------------------------------------
			// 'load'  -- once, after the UI's initial data load has finished
			// 'info'  -- cb(info)  after every /json/info parse
			// 'state' -- cb(state) after every state render (fetch and WebSocket alike)
			// 'ws'    -- cb(ws)    whenever a WebSocket is (re)connected
			on: function (evt, cb) {
				if (!hooks[evt]) { warn('unknown event "' + evt + '" (module "' + id + '")'); return ui; }
				hooks[evt].push({ ui: ui, cb: cb });
				return ui;
			},

			// AI: below section was generated by an AI
			// cb(value, msg) for every WebSocket message carrying top-level `key`.  The key
			// space is open: by convention a usermod uses its own name, but nothing enforces
			// it, and several modules may listen to one key.  A message is not read as state
			// when every one of its top-level keys has a listener.
			onMessage: function (key, cb) {
				(msgs[key] = msgs[key] || []).push({ ui: ui, cb: cb });
				return ui;
			},
			// AI: end

			// --- mounting --------------------------------------------------------------
			// This module's own element in a named slot, created on first use.  The module
			// owns everything inside it; the core owns where it sits.
			// AI: `o.top` (taken on first use) puts the element before the host's own content
			// rather than after it; top elements keep the order their modules asked in.
			slot: function (name, o) {
				var s = SLOTS[name];
				if (!s) { warn('unknown slot "' + name + '" (module "' + id + '")'); return d.createElement('div'); }
				var k = name + ' ' + id;
				if (!slotEls[k]) {
					var el = d.createElement(s.tag);
					el.className = 'um um-' + id;
					el.umTop = !!(o && o.top);
					slotEls[k] = el;
					attachSlot(name, el);
				}
				return slotEls[k];
			},

			// Repeating slot.  cb(el, item, state) runs once per item after every render;
			// `el` is this module's persistent element for that item.
			each: function (name, cb) {
				if (!REPEATS[name]) { warn('unknown repeating slot "' + name + '" (module "' + id + '")'); return ui; }
				(repeatCbs[name] = repeatCbs[name] || []).push({ ui: ui, cb: cb });
				return ui;
			},

			// A whole new tab: adds the button to the bottom bar and returns the (empty)
			// tab content element.  `label` defaults to the module id; `icon` is an entity
			// or markup for the icon font, defaulting to the generic info glyph.  Note the
			// bottom bar is hidden entirely in simplified UI mode, where a tab is therefore
			// unreachable -- check `simplified` if that matters to you.
			tab: function (o) {
				o = o || {};
				var content = d.createElement('div');
				content.className = 'tabcontent';
				content.id = 'um-' + id + (o.name ? '-' + o.name : '');
				d.querySelector('.container').appendChild(content);

				var idx = gEBCN('tablinks').length;
				var b = d.createElement('button');
				b.className = 'tablinks';
				b.innerHTML = '<i class="icons">' + (o.icon || '&#xe066;') + '</i><p class="tab-label">' + esc(o.label || id) + '</p>';
				b.onclick = function () { openTab(idx); };
				gId('bot').appendChild(b);

				// The sliding tab strip is sized from the tab count, so the core has to be
				// told; the id doubles as the location hash for this tab.
				registerTab(content.id);
				return content;
			},

			// Clone one of this module's build-time templates, by source file basename.
			tpl: function (name) {
				var t = gId('um-' + id + '-' + name);
				if (!t) { warn('no template "' + name + '" for module "' + id + '"'); return d.createDocumentFragment(); }
				return t.content.cloneNode(true);
			},

			// --- helpers ---------------------------------------------------------------
			send:  function (obj)            { return requestJson(obj); },
			url:   function (path)           { return getURL(path); },
			toast: function (msg, isErr)     { return showToast(msg, isErr); },

			// One row for the `info` slot, matching the core's own info rows.  `key` and
			// `val` are text when given as strings and appended as-is when given a node,
			// so a value taken from the device -- a segment or relay name, say -- can
			// never smuggle markup into the page.  Build controls as nodes, or clone them
			// from one of your templates.
			row: function (key, val, unit) {
				var tr = d.createElement('tr');
				tr.innerHTML = '<td class="keytd"></td><td class="valtd"></td>';
				cell(tr.children[0], key);
				cell(tr.children[1], val);
				if (unit) tr.children[1].appendChild(d.createTextNode(unit));
				return tr;
			},

			// One entry for the `buttons` slot, in the core's icon-button shape.  Supply
			// `href` to navigate (relative to the device, reverse-proxy safe) or `onclick`.
			// `label` is text; `icon` is markup for the icon font.
			link: function (o) {
				var wrap = d.createElement('div');
				var b = d.createElement('button');
				b.className = 'btn btn-xs';
				b.type = 'button';
				if (o.title) b.title = o.title;
				b.innerHTML = '<i class="icons btn-icon">' + (o.icon || '&#xe066;') + '</i>';
				b.onclick = o.href ? function () { window.location.href = getURL(o.href); } : o.onclick;
				var lbl = d.createElement('div');
				lbl.className = 'iconlabel';
				lbl.textContent = o.label || '';
				wrap.appendChild(b);
				wrap.appendChild(lbl);
				return wrap;
			}
		};
		return ui;
	}

	function attachSlot(name, el) {
		var host = SLOTS[name].host();
		if (!host) return;
		if (!el.umTop) { host.appendChild(el); return; }
		// AI: after the top elements already there, before the core's first child
		var a = host.firstChild;
		while (a && a.umTop && a !== el) a = a.nextSibling;
		host.insertBefore(el, a);
	}

	// Re-attach the elements of a volatile slot after the core rebuilt its host.
	function refill(name) {
		if (!SLOTS[name] || !SLOTS[name].volatile) return;
		for (var k in slotEls) if (k.indexOf(name + ' ') === 0) attachSlot(name, slotEls[k]);
	}

	var api = {
		v: API_VERSION,
		modules: mods, // registered facades, for inspection from the browser console

		// Called by the wrapper tools/cdata.js generates around each contributed script.
		// Registration is queued rather than run inline so that a module never has to care
		// where in the document its script landed.
		module: function (id, fn) {
			if (started) run({ id: id, fn: fn });
			else pending.push({ id: id, fn: fn });
		},

		// --- core hook points (index.js) ----------------------------------------------
		// Fire an event.  Cheap and safe to call unconditionally: with no modules loaded
		// every hook list is empty.
		_emit: function (evt, arg) {
			if (evt === 'info')  info  = arg;
			if (evt === 'state') state = arg;
			var h = hooks[evt];
			if (!h) return;
			for (var i = 0; i < h.length; i++) {
				(function (e) { guard(e.ui, "'" + evt + "' handler", function () { e.cb(arg); }); })(h[i]);
			}
		},

		// AI: below section was generated by an AI
		// Hand a parsed WebSocket message to the modules listening for its keys.  Returns
		// true when every top-level key had a listener.
		_msg: function (json) {
			var keys = 0, claimed = 0;
			for (var k in json) {
				keys++;
				var h = msgs[k];
				if (!h) continue;
				claimed++;
				for (var i = 0; i < h.length; i++) {
					(function (e) { guard(e.ui, "message '" + k + "'", function () { e.cb(json[k], json); }); })(h[i]);
				}
			}
			return keys > 0 && claimed === keys;
		},
		// AI: end

		// Re-attach a volatile slot's elements after the core rebuilt the host markup.
		_refill: refill,

		// Populate a repeating slot for a freshly rendered list of items.
		_fill: function (name, items, arg) {
			// Repeating slots are filled part-way through the render, before the 'state'
			// event; publish the payload now so ui.state agrees with the third callback
			// argument.
			if (arg) state = arg;
			var cbs = repeatCbs[name];
			if (!cbs || !cbs.length) return;
			var r = REPEATS[name];
			for (var i = 0; i < items.length; i++) {
				var item = items[i];
				var host = r.host(item);
				if (!host) continue;
				var anchor = r.before ? r.before(host) : null;
				for (var j = 0; j < cbs.length; j++) {
					var e = cbs[j];
					var k = name + ' ' + e.ui.id + ' ' + r.key(item);
					var el = repeatEls[k];
					if (!el) {
						el = d.createElement('div');
						el.className = 'um um-' + e.ui.id;
						repeatEls[k] = el;
					}
					if (anchor) host.insertBefore(el, anchor); else host.appendChild(el);
					(function (e, el, item) { guard(e.ui, "'" + name + "' handler", function () { e.cb(el, item, arg); }); })(e, el, item);
				}
			}
		}
	};

	// Events the core can raise.  Declared up front so on() can reject typos.
	['load', 'info', 'state', 'ws'].forEach(function (e) { hooks[e] = []; });

	// Run the queued module factories once the document is parsed, which is after index.js
	// has defined its globals and before onLoad() (which waits for window 'load').
	function run(m) {
		var ui = makeFacade(m.id);
		guard(ui, 'registration', function () { m.fn(ui); });
		mods.push(ui);
	}
	function start() {
		started = true;
		for (var i = 0; i < pending.length; i++) run(pending[i]);
		pending = [];
	}
	if (d.readyState === 'loading') d.addEventListener('DOMContentLoaded', start);
	else start();

	return api;
})();
