var d=document;
var loc = false, locip, locproto = "http:";

// Development build warning banner, shown on every page that loads common.js.
// Pages can opt out (e.g. because their layout assumes the viewport starts at y=0)
// by setting `window.__noDevBanner = true` before common.js loads.
// Skipped inside iframes since the embedding page already shows its own banner.
(function devBanner() {
	if (window.__noDevBanner) return;
	try { if (window.self !== window.top) return; } catch (e) { return; } // cross-origin iframe, be safe and skip
	function add() {
		if (d.getElementById('devBanner')) return;
		var css = d.createElement('style');
		css.textContent =
			'#devBanner{position:fixed;top:0;left:0;right:0;height:24px;line-height:24px;'+
			'background:repeating-linear-gradient(45deg,#a90,#a90 10px,#222 10px,#222 20px);'+
			'color:#fff;font:bold 11px/24px Helvetica,Verdana,sans-serif;letter-spacing:.5px;'+
			'text-align:center;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;'+
			'padding:0 6px;box-sizing:border-box;z-index:20000;text-shadow:0 1px 2px #000;}'+
			'body{padding-top:24px !important;}';
		d.head.appendChild(css);
		var b = cE('div');
		b.id = 'devBanner';
		b.textContent = '⚠ DEVELOPMENT BUILD — WORK IN PROGRESS — NOT FOR PRODUCTION USE';
		d.body.insertBefore(b, d.body.firstChild);
	}
	if (d.readyState === 'loading') d.addEventListener('DOMContentLoaded', add);
	else add();
})();

function H(pg="")   { window.open("https://kno.wled.ge/"+pg); }
function GH()       { window.open("https://github.com/wled-dev/WLED"); }
function gId(c)     { return d.getElementById(c); } // getElementById
function cE(e)      { return d.createElement(e); } // createElement
function gEBCN(c)   { return d.getElementsByClassName(c); } // getElementsByClassName
function gN(s)      { return d.getElementsByName(s)[0]; } // getElementsByName
function isE(o)     { return Object.keys(o).length === 0; } // isEmpty
function isO(i)     { return (i && typeof i === 'object' && !Array.isArray(i)); } // isObject
function isN(n)     { return !isNaN(parseFloat(n)) && isFinite(n); } // isNumber
// https://stackoverflow.com/questions/3885817/how-do-i-check-that-a-number-is-float-or-integer
function isF(n)     { return n === +n && n !== (n|0); } // isFloat
function isI(n)     { return n === +n && n === (n|0); } // isInteger
function toggle(el) { gId(el).classList.toggle("hide"); let n = gId('No'+el); if (n) n.classList.toggle("hide"); }
function tooltip(cont=null) {
	d.querySelectorAll((cont?cont+" ":"")+"[title]").forEach((element)=>{
		element.addEventListener("pointerover", ()=>{
			// save title
			element.setAttribute("data-title", element.getAttribute("title"));
			const tooltip = d.createElement("span");
			tooltip.className = "tooltip";
			tooltip.textContent = element.getAttribute("title");

			// prevent default title popup
			element.removeAttribute("title");

			let { top, left, width } = element.getBoundingClientRect();

			d.body.appendChild(tooltip);

			const { offsetHeight, offsetWidth } = tooltip;

			const offset = element.classList.contains("sliderwrap") ? 4 : 10;
			top -= offsetHeight + offset;
			left += (width - offsetWidth) / 2;

			tooltip.style.top = top + "px";
			tooltip.style.left = left + "px";
			tooltip.classList.add("visible");
		});

		element.addEventListener("pointerout", ()=>{
			d.querySelectorAll('.tooltip').forEach((tooltip)=>{
				tooltip.classList.remove("visible");
				d.body.removeChild(tooltip);
			});
			// restore title
			element.setAttribute("title", element.getAttribute("data-title"));
		});
	});
};
// sequential loading of external resources (JS or CSS) with retry, calls init() when done
function loadResources(files, init, retries = 10) {
	let i = 0, tries = 0;
	const loadNext = () => {
		if (i >= files.length) {
			d.documentElement.style.visibility = 'visible'; // make page visible after all files are loaded if it was hidden (prevent ugly display)
			if (init) {
				d.readyState === 'complete' ? init() : window.addEventListener('load', init);
			}
			return;
		}
		const file = files[i++];
		const isCSS = file.endsWith('.css');
		const el = d.createElement(isCSS ? 'link' : 'script');
		if (isCSS) {
			el.rel = 'stylesheet';
			el.href = file;
			const st = d.head.querySelector('style');
			if (st) d.head.insertBefore(el, st); // insert before any <style> to allow overrides
			else d.head.appendChild(el);
		} else {
			el.src = file;
			d.head.appendChild(el);
		}
		el.onload = () => { tries = 0; loadNext(); };
		el.onerror = () => {
			el.remove();
			if (isCSS && ++tries > retries) { tries = 0; loadNext(); return; } // don't block page visibility/init forever if CSS stays unavailable
			i--; // load this file again
			setTimeout(loadNext, 100);
		};
	};
	loadNext();
}
// Sequentially fetch JSON with retry on transient errors (e.g. 503 under low ESP8266 heap); returns null on 404 when optional
async function fetchJSON(path, optional = false, retries = 5) {
	for (let attempt = 0; !optional || attempt <= retries; attempt++) {
		try {
			const r = await fetch(getURL(path));
			if (r.ok) return await r.json();
			if (optional && r.status === 404) return null;
		} catch {}
		await new Promise(r => setTimeout(r, 300));
	}
	return null;
}
// https://www.educative.io/edpresso/how-to-dynamically-load-a-js-file-in-javascript
function loadJS(FILE_URL, async = true, preGetV = undefined, postGetV = undefined) {
	let scE = d.createElement("script");
	scE.setAttribute("src", FILE_URL);
	scE.setAttribute("type", "text/javascript");
	scE.setAttribute("async", async);
	d.body.appendChild(scE);
	// success event
	scE.addEventListener("load", () => {
		//console.log("File loaded");
		if (preGetV) preGetV();
		GetV();
		if (postGetV) postGetV();
	});
	// error event
	scE.addEventListener("error", (ev) => {
		console.log("Error on loading file", ev);
		alert("Loading of configuration script failed.\nIncomplete page data!");
	});
}
function getLoc() {
	let l = window.location;
	if (l.protocol == "file:") {
		loc = true;
		locip = localStorage.getItem('locIp');
		if (!locip) {
			locip = prompt("File Mode. Please enter WLED IP!");
			localStorage.setItem('locIp', locip);
		}
	} else {
		// guess the base url if WLED is behind a reverse proxy
		let paths = l.pathname.split("/").slice(1); // first is always empty
		// This assumes /settings/* pages are the only nested getLoc() caller
		// Needs to be revised if other nested pages are ever added (e.g. /tools/*)
		let settingsIndex = paths.lastIndexOf("settings");
		paths = paths.slice(0, settingsIndex); // if we don't have "settings", remove last entry (empty / or file)

		if (paths.length > 0) {
			locproto = l.protocol;
			loc = true;
			locip = l.hostname + (l.port ? ":" + l.port : "") + "/" + paths.join('/');
		}
	}
}
function getURL(path) { return (loc ? locproto + "//" + locip : "") + path; }
// HTML entity escaper – use on any remote/user-supplied text inserted into innerHTML
function esc(s)     { return String(s).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c])); }
// URL sanitizer – blocks javascript: and data: URIs, use for externally supplied URLs for some basic safety
function safeUrl(u) { return /^https?:\/\//.test(u) ? u : '#'; }
function B()          { window.open(getURL("/settings"),"_self"); }
var timeout;
function showToast(text, error = false) {
	var x = gId("toast");
	if (!x) { // not every page has its own
		x = cE("div");
		x.id = "toast";
		d.body.appendChild(x);
	}
	x.innerHTML = text;
	x.className = error ? "error":"show";
	clearTimeout(timeout);
	x.style.animation = 'none';
	timeout = setTimeout(function(){ x.className = x.className.replace("show", ""); }, 2900);
}
// AI: below section was generated by an AI
// Settings form <-> JSON helpers. Field names are ":"-separated JSON paths relative to a root path r,
// e.g. r="hw:led:matrix", name="panels:0:b" <-> {hw:{led:{matrix:{panels:[{b:...}]}}}}. Numeric path parts are array indexes.
// Types must match what the firmware expects (CJSON ignores mismatched types):
// checkbox -> bool, select value "true"/"false" -> bool, number/range input or numeric select -> number, otherwise string.
// Only named, enabled fields inside container e are used: give non-config helper inputs no name (use id).
// Optional data-s="n" on a number field: the form shows the stored value multiplied by n (e.g. ms in form, 1/10 s in cfg).
// Password fields: secrets are never sent to the client, only their length as "pskl" in the same object. jF() fills a
// placeholder of that length, and fJ() leaves the field out while it still holds the placeholder (stored secret is kept).
function fJ(r, e=d.Sf, o={}) { // form to JSON: builds into (and returns) o
	e.querySelectorAll("[name]").forEach(i => {
		let t = i.type, v = i.value;
		if (i.disabled || !t || /^(button|submit|reset|file)$/.test(t) || (t == "password" && v === (i.dataset.p ?? ""))) return;
		if (t == "checkbox") v = i.checked;
		else if (i.tagName == "SELECT" && /^(true|false)$/.test(v)) v = v == "true";
		else if (t == "number" || t == "range" || (i.tagName == "SELECT" && isN(v))) { if (v === "") return; v = i.dataset.s ? Math.round(v / i.dataset.s) : +v; }
		let p = (r ? r + ":" : "") + i.name, k = p.split(":"), b = o;
		for (let j = 0; j < k.length-1; j++) b = b[k[j]] ??= isN(k[j+1]) ? [] : {};
		b[k[k.length-1]] = v;
	});
	return o;
}
function jF(o, r, e=d.Sf) { // JSON to form: fills fields in e from object o (path r)
	if (r) for (let k of r.split(":")) o = o?.[k];
	e.querySelectorAll("[name]").forEach(i => {
		let k = i.name.split(":"), p = o, v;
		for (let j = 0; j < k.length-1; j++) p = p?.[k[j]];
		if (i.type == "password") { if (p?.pskl !== undefined) i.value = i.dataset.p = "*".repeat(p.pskl); return; }
		v = p?.[k[k.length-1]];
		if (v === undefined || v === null) return;
		if (i.type == "checkbox") i.checked = !!v; else i.value = i.dataset.s ? v * i.dataset.s : v;
	});
}
function lJ(cb, u="/json/cfg") { // load JSON from u, pass parsed object to cb
	fetch(getURL(u)).then(r => { if (!r.ok) throw r.status; return r.json(); }).then(cb).catch(x => showToast("Loading failed: " + x, true));
}
function pJ(o, cb, u="/json/cfg") { // POST object o to u, show result, cb(ok)
	fetch(getURL(u), {method:"POST", headers:{"Content-Type":"application/json"}, body:JSON.stringify(o)})
	.then(r => { showToast(r.ok ? "Settings saved" : "Save failed: " + r.status, !r.ok); cb?.(r.ok); })
	.catch(() => { showToast("Save failed", true); cb?.(false); });
}
// AI: end
async function uploadFile(fileObj, name, callback) {
	let file = fileObj.files?.[0]; // get first file, "?"" = optional chaining in case no file is selected
  if (!file) { callback?.(false); return; }
	if (/\.json$/i.test(name)) { // same as name.toLowerCase().endsWith('.json')
    try {
      const minified = JSON.stringify(JSON.parse(await file.text())); // validate and minify JSON
      file = new Blob([minified], { type: file.type || "application/json" });
    } catch (err) {
      if (!confirm("JSON invalid. Continue?")) { callback?.(false); return; }
      // proceed with original file if invalid but user confirms
    }
  }
	var req = new XMLHttpRequest();
	req.addEventListener('load', function(){showToast(this.responseText,this.status >= 400); if(callback) callback(this.status < 400);});
	req.addEventListener('error', function(e){showToast("Upload failed",true); if(callback) callback(false);});
	req.open("POST", "/upload");
	var formData = new FormData();
	formData.append("data", file, name);
	req.send(formData);
	fileObj.value = '';
}
// connect to WebSocket, use parent WS or open new, callback function gets passed the new WS object
function connectWs(onOpen) {
	let ws;
	try {	ws = top.window.ws;} catch (e) {}
	// reuse if open
	if (ws && ws.readyState === WebSocket.OPEN) {
		if (onOpen) onOpen(ws);
	} else {
		// create new ws connection
		getLoc(); // ensure globals are up to date
		let url = loc ? getURL('/ws').replace("http", "ws")
									: "ws://" + window.location.hostname + "/ws";
		ws = new WebSocket(url);
		ws.binaryType = "arraybuffer";
		if (onOpen) ws.onopen = () => onOpen(ws);
	}
	return ws;
}

// send LED colors to ESP using WebSocket and DDP protocol (RGB)
// ws: WebSocket object
// start: start pixel index
// len: number of pixels to send
// colors: Uint8Array with RGB values (3*len bytes)
function sendDDP(ws, start, len, colors, isESP8266=false) {
	if (!colors || colors.length < len * 3) return false; // not enough color data
	 // data must fit into one WebSocket frame of 1428 bytes, DDP header is 10+1 bytes -> 472 RGB pixels (ESP8266: 528 bytes -> 172 RGB pixels)
	let maxDDPpx = isESP8266 ? 172 : 472;
	if (!ws || ws.readyState !== WebSocket.OPEN) return false;
	// send in chunks of maxDDPpx
	for (let i = 0; i < len; i += maxDDPpx) {
		let cnt = Math.min(maxDDPpx, len - i);
		let off = (start + i) * 3; // DDP pixel offset in bytes
		let dLen = cnt * 3;
		let cOff = i * 3; // offset in color buffer
		let pkt = new Uint8Array(11 + dLen); // DDP header is 10 bytes, plus 1 byte for WLED websocket protocol indicator
		pkt[0] = 0x02; // DDP protocol indicator for WLED websocket. Note: below DDP protocol bytes are offset by 1
		pkt[1] = 0x40; // flags: 0x40 = no push, 0x41 = push (i.e. render), note: this is DDP protocol byte 0
		pkt[2] = 0x00; // upper nibble is reserved, lower nibble is sequence number, if set to 0 no sequence checking is done (if enabled)
		pkt[3] = 0x0B; // RGB, 8bit per channel
		pkt[4] = 0x01; // destination id (not used but 0x01 is default output)
		pkt[5] = (off >> 24) & 255; // DDP protocol 4-7 is offset
		pkt[6] = (off >> 16) & 255;
		pkt[7] = (off >> 8) & 255;
		pkt[8] = off & 255;
		pkt[9] = (dLen >> 8) & 255; // DDP protocol 8-9 is data length
		pkt[10] = dLen & 255;
		pkt.set(colors.subarray(cOff, cOff + dLen), 11);
		if(i + cnt >= len) {
			pkt[1] = 0x41;  //if this is last packet, set the "push" flag to render the frame
		}
		try {
			ws.send(pkt.buffer);
		} catch (e) {
			console.error(e);
			return false;
		}
	}
	return true;
}

// Pin utilities
function getOwnerName(o,t,n) {
	// Use firmware-provided name if available
	if(n) return n;
	if(!o) return "System"; // no owner provided
	if(o===0x85){ return getBtnTypeName(t); } // button pin
	return "UM #"+o;
}
function getBtnTypeName(t) {
	var n=["None","Reserved","Push","Push Inv","Switch","PIR","Touch","Analog","Analog Inv","Touch Switch"];
	var label = n[t] || "?";
	return 'Button <span style="font-size:10px;color:#888">'+label+'</span>';
}
function getCaps(p,c) {
	var r=[];
	// Use touch info from settings endpoint
	if(d.touch && d.touch.includes(p)) r.push("Touch");
	if(d.ro_gpio && d.ro_gpio.includes(p)) r.push("Input Only");
	// Use other caps from JSON (Analog, Boot, Input Only)
	if(c&0x02) r.push("Analog");
	if(c&0x08) r.push("Flash Boot");
	if(c&0x10) r.push("Bootstrap");
	return r.length?r.join(", "):"-";
}

// Fetch GPIO caps (/settings/s.js?p=11) then pin occupancy (/json/pins) with retry.
// Caches result in d.pinsData. Calls cb() when ready (or on failure).
// If page already loaded its own s.js (d.max_gpio set), skips caps load and goes straight to pins fetch.
function fetchPinInfo(cb, retries=5) {
	if (d.pinsData) { cb&&cb(); return; }
	var done=false, fr=retries;
	function doFetch() {
		fetch(getURL('/json/pins'))
			.then(r=>r.json())
			.then(j=>{ if(!done){done=true; d.pinsData=j.pins||[]; cb&&cb();} })
			.catch(()=>{ fr-->0 ? setTimeout(doFetch,100) : (!done&&(done=true,d.pinsData=[],cb&&cb())); });
	}
	if (d.max_gpio) { doFetch(); return; }
	// Load GPIO caps from s.js?p=11 first (sets d.rsvd/ro_gpio/max_gpio/touch/adc/um_p)
	d.max_gpio=50; d.rsvd=[]; d.ro_gpio=[]; d.touch=[]; d.adc=[]; d.um_p=[];
	var cr=retries;
	function tryCaps() {
		var s=cE("script"); s.src=getURL('/settings/s.js?p=11');
		d.body.appendChild(s);
		s.onload=function(){ GetV(); doFetch(); };
		s.onerror=function(){ cr-->0 ? setTimeout(tryCaps,100) : doFetch(); };
	}
	tryCaps();
}

// Pin dropdown utilities
// Create or rebuild a pin <select> from an <input> or existing <select>
// name: form field name, requirement flags bitmask: 1=output, 2=touch, 4=ADC
function makePinSelect(name, flags) {
	let el = gN(name);
	if (!el) return null;
	let v = parseInt(el.value);
	if (isNaN(v)) v = -1;

	let sel;
	if (el.tagName === "SELECT") {
		sel = el;
		while (sel.lastChild) sel.lastChild.remove();
	} else {
		sel = cE('select');
		sel.classList.add("pin");
		sel.name = el.name;
		if (el.required) sel.required = true;
		let oc = el.getAttribute("onchange");
		if (oc) sel.setAttribute("onchange", oc);
		el.parentElement.replaceChild(sel, el);
	}

	let hasV = false;
	for (let j = -1; j < (d.max_gpio||0); j++) {
		if (j > -1 && d.rsvd && d.rsvd.includes(j)) continue;
		if (j > -1 && (flags & 1) && d.ro_gpio && d.ro_gpio.includes(j)) continue;
		if (j > -1 && (flags & 2) && (!d.touch || !d.touch.includes(j))) continue;
		if (j > -1 && (flags & 4) && (!d.adc || !d.adc.includes(j))) continue;

		let pInfo = d.pinsData && d.pinsData.find(p => p.p === j);
		let used = j > -1 && pInfo && pInfo.a && j !== v;
		let txt = j === -1 ? ((flags & 4) && (!d.adc || d.adc.length === 0) ? "A0" : "unused") : `${j}`; // show A0 for analog pin on ESP8266
		if (used) txt += ` (${getOwnerName(pInfo.o, pInfo.t, pInfo.n)})`;
		// if (j > -1 && d.ro_gpio && d.ro_gpio.includes(j)) txt += " (R/O)"; // read only pins  note: removed as pin is not shown for outputs

		let opt = cE("option");
		opt.value = j;
		opt.text = txt;
		sel.appendChild(opt);

		if (j === v) { opt.selected = true; hasV = true; }
		else if (used) opt.disabled = true;
	}

	// Safety for invalid pins currently saved
	if (!hasV && v >= 0) {
		let opt = cE("option");
		opt.value = v; opt.text = v + " ⚠"; opt.selected = true;
		sel.insertBefore(opt, sel.options[1]);
	}
	sel.dataset.val = v;
	return sel;
}

// Convert pin <select> back to <input type="number">
function unmakePinSelect(name) {
	let sel = gN(name);
	if (!sel || sel.tagName !== "SELECT") return null;
	let inp = cE('input');
	inp.type = "number";
	inp.name = sel.name;
	inp.value = sel.value;
	inp.className = "s";
	if (sel.required) inp.required = true;
	let oc = sel.getAttribute("onchange");
	if (oc) inp.setAttribute("onchange", oc);
	sel.parentElement.replaceChild(inp, sel);
	return inp;
}
// Add option to select, auto-select matching data-val
function addOption(sel, txt, val) {
	if (!sel) return null;
	let opt = cE("option");
	opt.value = val;
	opt.text = txt;
	sel.appendChild(opt);
	if (sel.dataset.val !== undefined) {
		for (let i = 0; i < sel.options.length; i++) {
			if (sel.options[i].value == sel.dataset.val) { sel.selectedIndex = i; break; }
		}
	}
	return opt;
}
