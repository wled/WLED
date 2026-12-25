//page js
var loc = false, locip, locproto = "http:";
var isOn = false, nlA = false, isLv = false, isInfo = false, isNodes = false, syncSend = false/*, syncTglRecv = true*/;
var hasWhite = false, hasRGB = false, hasCCT = false, has2D = false;
var nlDur = 60, nlTar = 0;
var nlMode = false;
var segLmax = 0; // size (in pixels) of largest selected segment
var selectedFx = 0;
var selectedPal = 0;
var csel = 0; // selected color slot (0-2)
var cpick; // iro color picker
var currentPreset = -1;
var lastUpdate = 0;
var segCount = 0, ledCount = 0, lowestUnused = 0, maxSeg = 0, lSeg = 0;
var pcMode = false, pcModeA = false, lastw = 0, wW;
var simplifiedUI = false;
var tr = 7;
var d = document;
const ranges = RangeTouch.setup('input[type="range"]', {});
var palettesData;
var fxdata = [];
var pJson = {}, eJson = {}, lJson = {};
var plJson = {}; // array of playlists
var pN = "", pI = 0, pNum = 0;
var pmt = 1, pmtLS = 0;
var lastinfo = {};
var isM = false, mw = 0, mh=0;
var bsOpts = null; // blending style options snapshot, used for dynamic filtering based on matrix mode (iOS compatibility)
var ws, wsRpt=0;
var _selFxInterval = null; // interval ID for selected effect position update
var cfg = {
	theme:{base:"dark", bg:{url:"", rnd: false, rndGrayscale: false, rndBlur: false}, alpha:{bg:0.6,tab:0.8}, color:{bg:""}},
	comp :{colors:{picker: true, rgb: false, quick: true, hex: false},
		  labels:true, pcmbot:false, pid:true, seglen:false, segpwr:false, segexp:false,
		  css:true, hdays:false, fxdef:true, on:0, off:0, idsort: false}
};
// [year (0 for any year), month, day, duration in days, image url]
var hol = [
	[0, 12, 24, 4, "https://aircoookie.github.io/xmas.png"],		// christmas
	[0, 3, 17, 1, "https://images.alphacoders.com/491/491123.jpg"],	// st. Patrick's day
	[2027, 3, 28, 2, "https://aircoookie.github.io/easter.png"],	// easter 2027
	[2028, 4, 16, 2, "https://aircoookie.github.io/easter.png"],	// easter 2028
	//[2029, 4, 1, 2, "https://aircoookie.github.io/easter.png"],	// easter 2029
	[0, 7, 4, 1, "https://images.alphacoders.com/516/516792.jpg"],	// 4th of July
	[0, 1, 1, 1, "https://images.alphacoders.com/119/1198800.jpg"]	// new year
];

// load iro.js sequentially to avoid 503 errors, retries until successful
(function loadIro() {
	const l = d.createElement('script');
	l.src = 'iro.js';
	l.onload = () => {
		cpick = new iro.ColorPicker("#picker", {
			width: 260,
			wheelLightness: false,
			wheelAngle: 270,
			wheelDirection: "clockwise",
			layout: [{component: iro.ui.Wheel, options: {}}]
		});
		d.readyState === 'complete' ? onLoad() : window.addEventListener('load', onLoad);
	};
	l.onerror = () => setTimeout(loadIro, 100);
	document.head.appendChild(l);
})();


function handleVisibilityChange() {if (!d.hidden && new Date () - lastUpdate > 3000) requestJson();}
function sCol(na, col) {d.documentElement.style.setProperty(na, col);}
function gId(c) {return d.getElementById(c);}
function gEBCN(c) {return d.getElementsByClassName(c);}
function isEmpty(o) {for (const i in o) return false; return true;}
function isObj(i) {return (i && typeof i === 'object' && !Array.isArray(i));}
function isNumeric(n) {return !isNaN(parseFloat(n)) && isFinite(n);}
function esc(s) {return String(s).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));}

// returns true if dataset R, G & B values are 0
function isRgbBlack(a) {return (parseInt(a.r) == 0 && parseInt(a.g) == 0 && parseInt(a.b) == 0);}

// returns RGB color from a given dataset
function rgbStr(a) {return "rgb(" + a.r + "," + a.g + "," + a.b + ")";}

// brightness approximation for selecting white as text color if background bri < 127, and black if higher
function rgbBri(a) {return 0.2126*parseInt(a.r) + 0.7152*parseInt(a.g) + 0.0722*parseInt(a.b);}

// sets background of color slot selectors
function setCSL(cs)
{
	let w = cs.dataset.w ? parseInt(cs.dataset.w) : 0;
	let hasShadow = getComputedStyle(cs).textShadow !== "none";
	if (hasRGB && !isRgbBlack(cs.dataset)) {
		if (!hasShadow) cs.style.color = rgbBri(cs.dataset) > 127 ? "#000":"#fff"; // if text has no CSS "shadow"
		cs.style.background = (hasWhite && w > 0) ? `linear-gradient(180deg, ${rgbStr(cs.dataset)} 30%, rgb(${w},${w},${w}))` : rgbStr(cs.dataset);
	} else {
		if (hasRGB && !hasWhite) w = 0;
		cs.style.background = `rgb(${w},${w},${w})`;
		if (!hasShadow) cs.style.color = w > 127 ? "#000":"#fff";
	}
}

function applyCfg()
{
	cTheme(cfg.theme.base === "light");
	var bg = cfg.theme.color.bg;
	if (bg) sCol('--c-1', bg);
	var l = cfg.comp.labels;
	sCol('--tbp', l ? "14px 14px 10px 14px":"10px 22px 4px 22px");
	sCol('--bbp', l ? "9px 0 7px 0":"10px 0 4px 0");
	sCol('--bhd', l ? "block":"none"); // show/hide labels
	sCol('--bmt', l ? "0px":"5px");
	sCol('--t-b', cfg.theme.alpha.tab);
	sCol('--sgp', !cfg.comp.segpwr ? "block":"none"); // show/hide segment power
	size();
	localStorage.setItem('wledUiCfg', JSON.stringify(cfg));
	if (lastinfo.leds) updateUI(); // update component visibility
}

function tglHex()
{
	cfg.comp.colors.hex = !cfg.comp.colors.hex;
	applyCfg();
}

function tglTheme()
{
	cfg.theme.base = (cfg.theme.base === "light") ? "dark":"light";
	applyCfg();
}

function tglLabels()
{
	cfg.comp.labels = !cfg.comp.labels;
	applyCfg();
}

function tglRgb()
{
	cfg.comp.colors.rgb = !cfg.comp.colors.rgb;
	cfg.comp.colors.picker = !cfg.comp.colors.picker;
	applyCfg();
}

function cTheme(light) {
	if (light) {
	sCol('--c-1','#eee');
	sCol('--c-f','#000');
	sCol('--c-2','#ddd');
	sCol('--c-3','#bbb');
	sCol('--c-4','#aaa');
	sCol('--c-5','#999');
	sCol('--c-6','#999');
	sCol('--c-8','#888');
	sCol('--c-b','#444');
	sCol('--c-c','#333');
	sCol('--c-e','#111');
	sCol('--c-d','#222');
	sCol('--c-r','#a21');
	sCol('--c-g','#2a1');
	sCol('--c-l','#26c');
	sCol('--c-o','rgba(204, 204, 204, 0.9)');
	sCol('--c-sb','#0003'); sCol('--c-sbh','#0006');
	sCol('--c-tb','rgba(204, 204, 204, var(--t-b))');
	sCol('--c-tba','rgba(170, 170, 170, var(--t-b))');
	sCol('--c-tbh','rgba(204, 204, 204, var(--t-b))');
	gId('imgw').style.filter = "invert(0.8)";
	} else {
	sCol('--c-1','#111');
	sCol('--c-f','#fff');
	sCol('--c-2','#222');
	sCol('--c-3','#333');
	sCol('--c-4','#444');
	sCol('--c-5','#555');
	sCol('--c-6','#666');
	sCol('--c-8','#888');
	sCol('--c-b','#bbb');
	sCol('--c-c','#ccc');
	sCol('--c-e','#eee');
	sCol('--c-d','#ddd');
	sCol('--c-r','#e42');
	sCol('--c-g','#4e2');
	sCol('--c-l','#48a');
	sCol('--c-o','rgba(34, 34, 34, 0.9)');
	sCol('--c-sb','#fff3'); sCol('--c-sbh','#fff5');
	sCol('--c-tb','rgba(34, 34, 34, var(--t-b))');
	sCol('--c-tba','rgba(102, 102, 102, var(--t-b))');
	sCol('--c-tbh','rgba(51, 51, 51, var(--t-b))');
	gId('imgw').style.filter = "unset";
	}
}

function loadBg() {
	const { url: iUrl, rnd: iRnd } = cfg.theme.bg;
	const bg = gId('bg');
	const img = d.createElement("img");
	img.src = iUrl;
	if (!iUrl || iRnd) {
		const today = new Date();
		for (const holiday of (hol || [])) {
			const year = holiday[0] == 0 ? today.getFullYear() : holiday[0];
			const holidayStart = new Date(year, holiday[1]-1, holiday[2]);
			const holidayEnd = new Date(holidayStart);
			holidayEnd.setDate(holidayEnd.getDate() + holiday[3]);
			if (today >= holidayStart && today <= holidayEnd) img.src = holiday[4];
		}
	}
	img.addEventListener('load', (e) => {
		var a = parseFloat(cfg.theme.alpha.bg);
		if (isNaN(a)) a = 0.6;
		bg.style.opacity = a;
		bg.style.backgroundImage = `url(${img.src})`;
		gId('namelabel').style.color = "var(--c-c)"; // improve namelabel legibility on background image
	});
}

function loadSkinCSS(cId) {
	return new Promise((resolve, reject) => {
		if (gId(cId)) return resolve();
		const l = d.createElement('link');
		l.id = cId;
		l.rel = 'stylesheet';
		l.href = getURL('/skin.css');
		l.onload = resolve;
		l.onerror = reject;
		d.head.appendChild(l);
	});
}

function getURL(path) {
	return (loc ? locproto + "//" + locip : "") + path;
}
function onLoad()
{
	let l = window.location;
	if (l.protocol == "file:") {
		loc = true;
		locip = localStorage.getItem('locIp');
		if (!locip) {
			locip = prompt("File Mode. Please enter WLED IP!");
			localStorage.setItem('locIp', locip);
		}
	} else {
		// detect reverse proxy and/or HTTPS
		let pathn = l.pathname;
		let paths = pathn.slice(1,pathn.endsWith('/')?-1:undefined).split("/");
		locproto = l.protocol;
		locip = l.hostname + (l.port ? ":" + l.port : "");
		if (paths.length > 0 && paths[0]!=="") {
			loc = true;
			locip +=  "/" + paths.join('/');
		} else if (locproto==="https:") {
			loc = true;
		}
	}
	var sett = localStorage.getItem('wledUiCfg');
	if (sett) cfg = mergeDeep(cfg, JSON.parse(sett));

	tooltip();
	resetPUtil();
	initFilters();

	if (localStorage.getItem('pcm') == "true" || (!/Mobi/.test(navigator.userAgent) && localStorage.getItem('pcm') == null)) togglePcMode(true);
	applyCfg();
	if (cfg.comp.hdays) { //load custom holiday list
		fetch(getURL("/holidays.json"), {	// may be loaded from external source
			method: 'get'
		})
		.then((res)=>{
			//if (!res.ok) showErrorToast();
			return res.json();
		})
		.then((json)=>{
			if (Array.isArray(json)) hol = json;
			//TODO: do some parsing first
		})
		.catch((e)=>{
			console.log("No array of holidays in holidays.json. Defaults loaded.");
		})
		.finally(()=>{
			loadBg();
		});
	} else
		loadBg();

	selectSlot(0);
	updateTablinks(0);
	handleLocationHash();
	cpick.on("input:end", () => {setColor(1);});
	cpick.on("color:change", () => {updatePSliders()});
	pmtLS = localStorage.getItem('wledPmt');

	// Load initial data sequentially, no parallel requests to avoid "503" errors when heap is low (slower but much more reliable)
	(async ()=>{
		try {
			await loadPalettes();        // loads base palettes and builds #pallist (safe first)
			await loadFXData();          // loads fx data
			await loadFX();              // populates effect list
			await requestJson();         // updates info variables
			await loadPalettesData();    // fills palettesData[] for previews
			populatePalettes();          // repopulate with custom palettes now that cpalcount is known
			if(pmt == pmtLS) populatePresets(true); // load presets from localStorage if signature matches (i.e. no device reboot)
			else await loadPresets();    // load and populate presets
			if (cfg.comp.css) await loadSkinCSS('skinCss');
			if (!ws) makeWS();
		} catch(e) {
			showToast("Init failed: " + e, true);
		}
	})();
	resetUtil();

	d.addEventListener("visibilitychange", handleVisibilityChange, false);
	//size();
	gId("cv").style.opacity=0;
	d.querySelectorAll('input[type="range"]').forEach((sl)=>{
		sl.addEventListener('touchstart', toggleBubble);
		sl.addEventListener('touchend', toggleBubble);
	});
	// limiter for all number inputs except segment inputs: limit inputs instantly  note: segment inputs are special if matrix is enabled, they allow for trailing strips, need a lot of special cases to handle that
	d.addEventListener("input", function(e) {
		const t = e.target;
		if (t.tagName === "INPUT" && t.type === "number" && !(t.id && t.id.startsWith("seg"))) {
			let val = parseFloat(t.value);
			const max = parseFloat(t.max);
			const min = parseFloat(t.min);

			if (!isNaN(val)) {
				if (val > max) t.value = max;
				if (val < min) t.value = min;
				if (t.oninput) t.oninput(); // refresh UI labels
			}
		}
	}, false);
}

function updateTablinks(tabI)
{
	var tablinks = gEBCN("tablinks");
	for (var i of tablinks) i.classList.remove('active');
	tablinks[tabI].classList.add('active');
}

function openTab(tabI, force = false)
{
	if (pcMode && !force) return;
	iSlide = tabI;
	_C.classList.toggle('smooth', false);
	_C.style.setProperty('--i', iSlide);
	updateTablinks(tabI);
	switch (tabI) {
		case 0: window.location.hash = "Colors"; break;
		case 1: window.location.hash = "Effects"; break;
		case 2: window.location.hash = "Segments"; break;
		case 3: window.location.hash = "Presets"; break;
	}
}

function handleLocationHash() {
	switch (window.location.hash) {
		case "#Colors": openTab(0); break;
		case "#Effects": openTab(1); break;
		case "#Segments": openTab(2); break;
		case "#Presets": openTab(3); break;
	}
}

var timeout;
function showToast(text, error = false)
{
	var x = gId('toast');
	//if (error) text += '<i class="icons btn-icon" style="transform:rotate(45deg);position:absolute;top:10px;right:0px;" onclick="clearErrorToast(100);">&#xe18a;</i>';
	x.innerHTML = text;
	x.classList.add(error ? 'error':'show');
	clearTimeout(timeout);
	x.style.animation = 'none';
	timeout = setTimeout(()=>{ x.classList.remove('show'); }, 2900);
	if (error) console.log(text);
}

function showErrorToast()
{
	gId('connind').style.backgroundColor = "var(--c-r)";
	showToast('Connection to light failed!', true);
}

function clearErrorToast(n=5000)
{
	var x = gId('toast');
	if (x.classList.contains('error')) {
		clearTimeout(timeout);
		timeout = setTimeout(()=>{
			x.classList.remove('show');
			x.classList.remove('error');
		}, n);
	}
}

function getRuntimeStr(rt)
{
	var t = parseInt(rt);
	var days = Math.floor(t/86400);
	var hrs = Math.floor((t - days*86400)/3600);
	var mins = Math.floor((t - days*86400 - hrs*3600)/60);
	var str = days ? (days + " " + (days == 1 ? "day" : "days") + ", ") : "";
	str += (hrs || days) ? (hrs + " " + (hrs == 1 ? "hour" : "hours")) : "";
	if (!days && hrs) str += ", ";
	if (t > 59 && !days) str += mins + " min";
	if (t < 3600 && t > 59) str += ", ";
	if (t < 3600) str += (t - mins*60) + " sec";
	return str;
}

function inforow(key, val, unit = "")
{
	return `<tr><td class="keytd">${key}</td><td class="valtd">${val}${unit}</td></tr>`;
}

function getLowestUnusedP()
{
	var l = 1;
	for (var key in pJson) if (key == l) l++;
	if (l > 250) l = 250;
	return l;
}

function checkUsed(i)
{
	var id = gId(`p${i}id`).value;
	if (pJson[id] && (i == 0 || id != i))
		gId(`p${i}warn`).innerHTML = `&#9888; Overwriting ${pName(id)}!`;
	else
		gId(`p${i}warn`).innerHTML = id>250?"&#9888; ID must be 250 or less.":"";
}

function pName(i)
{
	var n = "Preset " + i;
	if (pJson && pJson[i] && pJson[i].n) n = pJson[i].n;
	return esc(n);
}

function isPlaylist(i)
{
	if (isNumeric(i)) return pJson[i].playlist && pJson[i].playlist.ps;
	if (isObj(i)) return i.playlist && i.playlist.ps;
	return false;
}

function papiVal(i)
{
	if (!pJson || !pJson[i]) return "";
	var o = Object.assign({},pJson[i]);
	if (o.win) return o.win;
	delete o.n; delete o.p; delete o.ql;
	return JSON.stringify(o);
}

function qlName(i)
{
	if (!pJson || !pJson[i] || !pJson[i].ql) return "";
	return esc(pJson[i].ql);
}

function cpBck()
{
	var copyText = gId("bck");

	copyText.select();
	copyText.setSelectionRange(0, 999999);
	d.execCommand("copy");
	showToast("Copied to clipboard!");
}

function presetError(empty)
{
	var hasBackup = false; var bckstr = "";
	try {
		bckstr = localStorage.getItem("wledP");
		if (bckstr.length > 10) hasBackup = true;
	} catch (e) {}

	var cn = `<div class="pres c" style="padding:8px;margin-bottom:8px;${empty?'':'cursor:pointer;'}" ${empty?'':'onclick="loadPresets();"'}>`;
	if (empty)
		cn += `You have no presets yet!`;
	else
		cn += `Sorry, there was an issue loading your presets!`;

	if (hasBackup) {
		cn += `<br><br>`;
		if (empty)
			cn += `However, there is backup preset data of a previous installation available.<br>(Saving a preset will hide this and overwrite the backup)`;
		else
			cn += `Here is a backup of the last known good state:`;
		cn += `<textarea id="bck"></textarea><br><button class="btn" style="margin-top:12px;" onclick="cpBck()">Copy to clipboard</button>`;
		cn += `<br><button type="button" class="btn" style="margin-top:12px;" onclick="restore(gId('bck').value)">Restore</button>`;
	}
	cn += `</div>`;
	gId('pcont').innerHTML = cn;
	if (hasBackup) gId('bck').value = bckstr;
}

function restore(txt) {
	var req = new XMLHttpRequest();
	req.addEventListener('load', function(){showToast(this.responseText,this.status >= 400)});
	req.addEventListener('error', function(e){showToast(e.stack,true);});
	req.open("POST", getURL("/upload"));
	var formData = new FormData();
	var b = new Blob([txt], {type: "application/json"});
	formData.append("data", b, '/presets.json');
	req.send(formData);
	setTimeout(loadPresets, 2000);
	return false;
}

async function loadPresets() {
	return new Promise((resolve) => {
		fetch(getURL('/presets.json'), {method: 'get'})
		.then(res => res.status=="404" ? {"0":{}} : res.json())
		.then(json => {
			pJson = json;
			populatePresets();
			resolve();
		})
		.catch(() => {
			presetError(false);
			resolve();
		})
	});
}

async function loadPalettes(retry=0) {
	return new Promise((resolve) => {
		fetch(getURL('/json/palettes'), {method: 'get'})
		.then(res => res.ok ? res.json() : Promise.reject())
		.then(json => {
			lJson = Object.entries(json);
			populatePalettes();
			resolve();
		})
		.catch((e) => {
			if (retry<5) {
				setTimeout(() => loadPalettes(retry+1).then(resolve), 100);
			} else {
				showToast(e, true);
				resolve();
			}
		});
	});
}

async function loadFX(retry=0) {
	return new Promise((resolve) => {
		fetch(getURL('/json/effects'), {method: 'get'})
		.then(res => res.ok ? res.json() : Promise.reject())
		.then(json => {
			eJson = Object.entries(json);
			populateEffects();
			resolve();
		})
		.catch((e) => {
			if (retry<5) {
				setTimeout(() => loadFX(retry+1).then(resolve), 100);
			} else {
				showToast(e, true);
				resolve();
			}
		});
	});
}

async function loadFXData(retry=0) {
	return new Promise((resolve) => {
		fetch(getURL('/json/fxdata'), {method: 'get'})
		.then(res => res.ok ? res.json() : Promise.reject())
		.then(json => {
			fxdata = json||[];
			fxdata.shift();
			fxdata.unshift(";!;");
			resolve();
		})
		.catch((e) => {
			fxdata = [];
			if (retry<5) {
				setTimeout(() => loadFXData(retry+1).then(resolve), 100);
			} else {
				showToast(e, true);
				resolve();
			}
		});
	});
}

var pQL = [];
function populateQL()
{
	var cn = "";
	if (pQL.length > 0) {
		pQL.sort((a,b) => (a[0]>b[0]));
		cn += `<p class="labels hd">Quick load</p>`;
		for (var key of (pQL||[])) {
			cn += `<button class="btn btn-xs psts" id="p${key[0]}qlb" title="${key[2]?key[2]:''}" onclick="setPreset(${key[0]});">${key[1]}</button>`;
		}
		gId('pql').classList.add('expanded');
	} else gId('pql').classList.remove('expanded');
	gId('pql').innerHTML = cn;
}

function populatePresets(fromls)
{
	if (fromls) pJson = JSON.parse(localStorage.getItem("wledP"));
	if (!pJson) {loadPresets(); return;} // note: no await as this is a fallback that should not be needed as init function fetches pJson
	delete pJson["0"];
	var cn = "";
	var arr = Object.entries(pJson).sort(cmpP);
	pQL = [];
	var is = [];
	pNum = 0;
	for (var key of (arr||[]))
	{
		if (!isObj(key[1])) continue;
		let i = parseInt(key[0]);
		var qll = key[1].ql;
		if (qll) pQL.push([i, esc(qll), pName(i)]);
		is.push(i);

		cn += `<div class="pres lstI" id="p${i}o">`;
		if (cfg.comp.pid) cn += `<div class="pid">${i}</div>`;
		cn += `<div class="pname lstIname" onclick="setPreset(${i})">${i==lastinfo.leds.bootps?"<i class='icons btn-icon'>&#xe410;</i>":""}${isPlaylist(i)?"<i class='icons btn-icon'>&#xe139;</i>":""}${pName(i)}
	<i class="icons edit-icon flr" id="p${i}nedit" onclick="tglSegn(${i+100})">&#xe2c6;</i></div>
	<i class="icons e-icon flr" id="sege${i+100}" onclick="expand(${i+100})">&#xe395;</i>
	<div class="presin lstIcontent" id="seg${i+100}"></div>
</div>`;
		pNum++;
	}

	gId('pcont').innerHTML = cn;
	if (pNum > 0) {
		if (pmtLS != pmt && pmt != 0) {
			localStorage.setItem("wledPmt", pmt);
			pJson["0"] = {};
			localStorage.setItem("wledP", JSON.stringify(pJson));
		}
		pmtLS = pmt;
	} else { presetError(true); }
	updatePA();
	populateQL();
}

function parseInfo(i) {
	lastinfo = i;
	var name = i.name;
	gId('namelabel').innerHTML = esc(name);
	if (!name.match(/[\u3040-\u30ff\u3400-\u4dbf\u4e00-\u9fff\uf900-\ufaff\uff66-\uff9f\u3131-\uD79D]/))
		gId('namelabel').style.transform = "rotate(180deg)"; // rotate if no CJK characters
	if (name === "Dinnerbone") d.documentElement.style.transform = "rotate(180deg)"; // Minecraft easter egg
	if (i.live) name = "(Live) " + name;
	if (loc)    name = "(L) " + name;
	d.title      = name;
	simplifiedUI = i.simplifiedui;
	ledCount     = i.leds.count;
	//syncTglRecv   = i.str;
	maxSeg       = i.leds.maxseg;
	pmt          = i.fs.pmt;
	gId('buttonNodes').style.display = lastinfo.ndc > 0 ? null:"none";
	// do we have a matrix set-up
	mw = i.leds.matrix ? i.leds.matrix.w : 0;
	mh = i.leds.matrix ? i.leds.matrix.h : 0;
	isM = mw>0 && mh>0;
	if (!bsOpts) bsOpts = Array.from(gId('bs').options).map(o => o.cloneNode(true)); // snapshot all options on first call
	const bsSel = gId('bs');
	// note: style.display='none' for option elements is not supported on all browsers (notably iOS)
	bsSel.replaceChildren(...bsOpts.filter(o => isM || o.dataset.type !== "2D").map(o => o.cloneNode(true))); // allow all in matrix mode, filter 2D blends otherwise
	if (!isM) {
		gId("filter2D").classList.add('hide'); // hide 2D effects in non-matrix mode
	} else {
		gId("filter2D").classList.remove('hide');
	}
	gId("updBt").style.display = (i.opt & 1) ? '':'none';
//	if (i.noaudio) {
//		gId("filterVol").classList.add("hide");
//		gId("filterFreq").classList.add("hide");
//	}
//	if (!i.u || !i.u.AudioReactive) {
//		gId("filterVol").classList.add("hide"); hideModes(" ♪"); // hide volume reactive effects
//		gId("filterFreq").classList.add("hide"); hideModes(" ♫"); // hide frequency reactive effects
//	}
	// Check for version upgrades on page load
	checkVersionUpgrade(i);
}

//https://stackoverflow.com/questions/2592092/executing-script-elements-inserted-with-innerhtml
//var setInnerHTML = function(elm, html) {
//	elm.innerHTML = html;
//	Array.from(elm.querySelectorAll("script")).forEach( oldScript => {
//	  const newScript = d.createElement("script");
//	  Array.from(oldScript.attributes)
//		.forEach( attr => newScript.setAttribute(attr.name, attr.value) );
//	  newScript.appendChild(d.createTextNode(oldScript.innerHTML));
//	  oldScript.parentNode.replaceChild(newScript, oldScript);
//	});
//}
//setInnerHTML(obj, html);

function populateInfo(i)
{
	var cn="";
	var pwr = i.leds.pwr;
	var pwru = "Not calculated";
	if (pwr > 1000) {pwr /= 1000; pwr = pwr.toFixed((pwr > 10) ? 0 : 1); pwru = pwr + " A";}
	else if (pwr > 0) {pwr = 50 * Math.round(pwr/50); pwru = pwr + " mA";}
	var urows="";
	if (i.u) {
		for (const [k, val] of Object.entries(i.u)) {
			if (val[1])
				urows += inforow(k,val[0],val[1]);
			else
				urows += inforow(k,val);
		}
	}
	var vcn = "Kuuhaku";
	if (i.cn) vcn = i.cn;

	cn += `v${i.ver} <i>"${vcn}"</i>${i.release ? '<br>('+i.release+')' : ''}<br><br><table>
${urows}
${urows===""?'':'<tr><td colspan=2><hr style="height:1px;border-width:0;color:gray;background-color:gray"></td></tr>'}
${i.opt&0x100?inforow("Debug","<button class=\"btn btn-xs\" onclick=\"requestJson({'debug':"+(i.opt&0x0080?"false":"true")+"});\"><i class=\"icons "+(i.opt&0x0080?"on":"off")+"\">&#xe08f;</i></button>"):''}
${inforow("Build",i.vid)}
${inforow("Signal strength",i.wifi.signal +"% ("+ i.wifi.rssi, " dBm)")}
${i.wifi.band?inforow("WiFi band",i.wifi.band + " (Ch " + i.wifi.channel + ")"):""}
${inforow("Uptime",getRuntimeStr(i.uptime))}
${inforow("Time",i.time)}
${inforow("Free heap",(i.freeheap/1024).toFixed(1)," kB")}
${i.psram?inforow("Free PSRAM",(i.psram/1024).toFixed(1)," kB"):""}
<tr><td colspan=2><hr class="sml"></td></tr>
${i.leds.count?inforow("Total LEDs",i.leds.count):""}
${inforow("Estimated current",pwru)}
${inforow("Average FPS",i.leds.fps)}
<tr><td colspan=2><hr class="sml"></td></tr>
${inforow("MAC address",i.mac)}
${inforow("CPU clock",i.clock," MHz")}
${inforow("Flash size",i.flash," MB")}
${inforow("Filesystem",i.fs.u + "/" + i.fs.t + " kB (" +Math.round(i.fs.u*100/i.fs.t) + "%)")}
${inforow("Environment",i.arch + " " + i.core + ( i.lwip ? " (" + i.lwip + ")" : ""))}
${i.repo?inforow("GitHub","<a href=\"https://github.com/"+i.repo+"\" target=\"_blank\" rel=\"noopener noreferrer\">" + i.repo + "</a>"):""}
</table>`;
	gId('kv').innerHTML = cn;
	//  update all sliders in Info
	d.querySelectorAll('#kv .sliderdisplay').forEach((sd,i) => {
		let s = sd.previousElementSibling;
		if (s) updateTrail(s);
	});
}
function esc(s) { return String(s).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c])); }
// AI: below section was generated by an AI
const MOD_DEF = [
	{t:0, n:"Copy Segment",    d:[0]},
	{t:1, n:"Color Adjust",    d:[128,0,128], p:[{i:"&#xe2a6;",t:"Brightness"},{l:"Hue"},{l:"Saturation"}]},
	{t:2, n:"Rotate",          d:[0,0],       p:[{i:"&#xe325;",t:"Speed",e:30},{l:"Angle"}], d2:1},
	{t:3, n:"Zoom",            d:[0,128,128], p:[{i:"&#xe325;",t:"Speed",e:30},{l:"Start"},{l:"End"}], d2:1},
	{t:4, n:"Spatial Blur",    d:[16],        p:[{l:"Blur",e:30}]},
	{t:5, n:"Temporal Smooth", d:[2],         p:[{l:"Smooth",e:30}]}
];
// Map UI slider position (0..255) to linear 8-bit API parameter using a zero-anchored exponential curve (b > 0).
function modSlToP(s, b) {
	s = Math.max(0, Math.min(255, parseInt(s)||0));
	if (!b) return s;
	return s === 0 ? 0 : Math.max(1, Math.round(255 * (Math.pow(b, s / 255) - 1) / (b - 1)));
}
// Inverse of modSlToP: map linear 8-bit API parameter (0..255) back to curved UI slider position (0..255).
function modPToSl(p, b) {
	p = Math.max(0, Math.min(255, parseInt(p)||0));
	if (!b || p === 0) return p;
	return Math.round(255 * Math.log(1 + (b - 1) * (p / 255)) / Math.log(b));
}
var segMods = {};

function renderMods(s, isM2, segs)
{
	let ms = segMods[s] || [];
	let used = ms.map(m => m.t);
	let opts = MOD_DEF.filter(d => !used.includes(d.t) && (!d.d2 || isM2) && (d.t !== 0 || segs.length > 1))
		.map(d => `<option value="${d.t}">${d.n}</option>`).join('');
	let h = `<div class="lbl-l">`;
	if (opts) {
		h += `<div class="sel-p"><select class="sel-ple" onchange="if(this.value!=='')addMod(${s},parseInt(this.value));this.value='';"><option value="">Add modifier</option>${opts}</select></div>`;
	}
	ms.forEach((m, mi) => {
		let d = MOD_DEF[m.t];
		if (!d) return;
		let stackControl = `<label class="modc" title="Per Segment"><i class="icons">&#xe34b;</i><input type="checkbox" ${!(m.f&2)?'checked':''} onchange="setModF(${s},${mi},2,!this.checked)"></label>`;
		h += `<div class="modb"><div class="modh"><span class="modtitle"><b>${d.n}</b><input type="checkbox" title="Enable" ${(m.f&1)?'checked':''} onchange="tglModEn(${s},${mi})"></span><span class="modhc">`+
			stackControl+
			`<button class="btn btn-xs" title="Remove" onclick="delMod(${s},${mi})">&#215;</button></span></div>`;
		if (m.t === 0) {
			let srcId = m.p[0] || 0;
			let src = segs.find(x => parseInt(x.id) === srcId);
			let src2D = isM && src && (src.stop - src.start > 1) && (src.stopY - src.startY > 1);
			let sOpts = segs.filter(x => parseInt(x.id) !== s)
				.map(x => { let id = parseInt(x.id); return `<option value="${id}" ${srcId==id?'selected':''}>${x.n?esc(x.n):('Segment '+id)}</option>`; }).join('');
			h += `<div class="modr"><span>Source</span><select onchange="setModP(${s},${mi},0,this.value)">${sOpts||'<option value="">-</option>'}</select></div>`;
			h += `<div class="modr">`+
				(src2D ? `<label><input type="checkbox" ${(m.f&4)?'checked':''} onchange="setModF(${s},${mi},4,this.checked)"> Swap axis</label>` : '')+
				`<label><input type="checkbox" ${(m.f&8)?'checked':''} onchange="setModF(${s},${mi},8,this.checked)"> Align right</label>`+
				(src2D ? `<label><input type="checkbox" ${(m.f&16)?'checked':''} onchange="setModF(${s},${mi},16,this.checked)"> Align bottom</label>` : '')+
				`</div>`;
		} else {
			(d.p || []).forEach((pd, k) => {
				let lbl = pd.i ? `<i class="icons mod-ico" title="${pd.t}">${pd.i}</i>` : `<span>${pd.l}</span>`;
				let v = modPToSl(m.p[k] ?? d.d[k], pd.e); // convert linear API value to curved slider position when pd.e is set
				h += `<div class="modr">${lbl}<div class="sliderwrap il" title="${pd.t||pd.l}"><input id="modsl${s}_${mi}_${k}" class="noslide mod-sl" max="255" min="0" type="range" value="${v}" oninput="updateTrail(this)" onchange="setModP(${s},${mi},${k},this.value)"/><div class="sliderdisplay"></div></div></div>`;
			});
			if (m.t === 2 || m.t === 3) {
				let ed = (m.f >> 2) & 3;
				h += `<div class="modr"><span>Edge  <select onchange="setModEdge(${s},${mi},this.value)"><option value="0" ${ed==0?'selected':''}>Crop</option><option value="1" ${ed==1?'selected':''}>Wrap</option><option value="2" ${ed==2?'selected':''}>Mirror</option></select></span>`+
					(m.t === 2 ? `<label><input type="checkbox" ${(m.f&16)?'checked':''} onchange="setModF(${s},${mi},16,this.checked)"> Reverse</label>` : '')+
					`</div>`;
			}
		}
		h += `</div>`;
	});
	return h + `</div>`;
}

function sendMods(s) { hideTooltip(); requestJson({"seg":{"id":s,"m":segMods[s]||[]}}); }
function addMod(s, t) {
	let d = MOD_DEF[t]; if (!d) return;
	if (!segMods[s]) segMods[s] = [];
	let p = d.d.slice();
	if (t === 0 && p[0] === s) p[0] = Object.keys(segMods).map(Number).find(id => id !== s) ?? 0;
	segMods[s].push({t:t, f:3, p:p});
	sendMods(s);
}
function delMod(s, mi) { segMods[s].splice(mi, 1); sendMods(s); }
function tglModEn(s, mi) { segMods[s][mi].f ^= 1; sendMods(s); }
function setModP(s, mi, k, v) {
	let m = segMods[s][mi], d = MOD_DEF[m.t], b = d && d.p && d.p[k] ? d.p[k].e : 0;
	let sl = Math.max(0, Math.min(255, parseInt(v)||0));
	let nv = modSlToP(sl, b); // convert curved slider position back to linear 8-bit API value
	if (b) {
		// Prevent small steps (e.g. keyboard arrows) from stalling on the same quantized value in the expanded low end
		let ov = m.p[k] ?? d.d[k], osl = modPToSl(ov, b);
		if (nv === ov && sl !== osl) nv = Math.max(0, Math.min(255, ov + Math.sign(sl - osl)));
	}
	m.p[k] = nv;
	sendMods(s);
}
function setModF(s, mi, mask, on) { let m = segMods[s][mi]; m.f = on ? (m.f | mask) : (m.f & ~mask); sendMods(s); }
function setModEdge(s, mi, e) { let m = segMods[s][mi]; m.f = (m.f & ~12) | ((parseInt(e)&3)<<2); sendMods(s); }
// AI: end
function populateSegments(s)
{
	let focusedModSlider = d.activeElement && d.activeElement.classList.contains('mod-sl') ? d.activeElement.id : '';
	var cn = "";
	let li = lastinfo;
	segMods = {};
	segCount = 0; lowestUnused = 0; lSeg = 0;

	for (var inst of (s.seg||[])) {
		segCount++;

		let i = parseInt(inst.id);
		if (i == lowestUnused) lowestUnused = i+1;
		if (i > lSeg) lSeg = i;

		let sg = gId(`seg${i}`);
		let exp = sg ? (sg.classList.contains('expanded') || (i===0 && cfg.comp.segexp)) : false;

		// segment set icon color
		let cG = "var(--c-b)";
		switch (inst.set) {
			case 1: cG = "var(--c-r)"; break;
			case 2: cG = "var(--c-g)"; break;
			case 3: cG = "var(--c-l)"; break;
		}

		let segp = `<div id="segp${i}" class="sbs">`+
						`<i class="icons slider-icon pwr ${inst.on ? "act":""}" id="seg${i}pwr" title="Power" onclick="setSegPwr(${i})">&#xe08f;</i>`+
						`<div class="sliderwrap il" title="Opacity/Brightness">`+
							`<input id="seg${i}bri" class="noslide" onchange="setSegBri(${i})" oninput="updateTrail(this)" max="255" min="1" type="range" value="${inst.bri}" />`+
							`<div class="sliderdisplay"></div>`+
						`</div>`+
					`</div>`;
		let staX = inst.start;
		let stoX = inst.stop;
		let staY = inst.startY;
		let stoY = inst.stopY;
		let isMSeg = isM && staX<mw*mh; // 2D matrix segment
		segMods[i] = Array.isArray(inst.m) ? inst.m.map(m => ({t:m.t, f:m.f??3, p:m.p?m.p.slice():[]})) : [];
		let rvXck = `<label class="check revchkl">Reverse ${isM?'':'direction'}<input type="checkbox" id="seg${i}rev" onchange="setRev(${i})" ${inst.rev?"checked":""}><span class="checkmark"></span></label>`;
		let miXck = `<label class="check revchkl">Mirror<input type="checkbox" id="seg${i}mi" onchange="setMi(${i})" ${inst.mi?"checked":""}><span class="checkmark"></span></label>`;
		let rvYck = "", miYck ="";
		let smpl = simplifiedUI ? 'hide' : '';
		if (isMSeg) {
			rvYck = `<label class="check revchkl">Reverse<input type="checkbox" id="seg${i}rY" onchange="setRevY(${i})" ${inst.rY?"checked":""}><span class="checkmark"></span></label>`;
			miYck = `<label class="check revchkl">Mirror<input type="checkbox" id="seg${i}mY" onchange="setMiY(${i})" ${inst.mY?"checked":""}><span class="checkmark"></span></label>`;
		}
		let map2D = `<div id="seg${i}map2D" data-map="map2D" class="lbl-s hide">Expand 1D FX<br>`+
						`<div class="sel-p"><select class="sel-p" id="seg${i}m12" onchange="setM12(${i})">`+
							`<option value="0" ${inst.m12==0?' selected':''}>Pixels</option>`+
							`<option value="1" ${inst.m12==1?' selected':''}>Bar</option>`+
							`<option value="2" ${inst.m12==2?' selected':''}>Arc</option>`+
							`<option value="3" ${inst.m12==3?' selected':''}>Corner</option>`+
							`<option value="4" ${inst.m12==4?' selected':''}>Pinwheel</option>`+
						`</select></div>`+
					`</div>`;
		let blend = `<div class="lbl-l">Blend mode<br>`+
						`<div class="sel-p"><select class="sel-ple" id="seg${i}bm" onchange="setBm(${i})">`+
							`<option value="0" ${inst.bm==0?' selected':''}>Top/Default</option>`+
							`<option value="1" ${inst.bm==1?' selected':''}>Bottom/None</option>`+
							`<option value="2" ${inst.bm==2?' selected':''}>Add</option>`+
							`<option value="3" ${inst.bm==3?' selected':''}>Subtract</option>`+
							`<option value="4" ${inst.bm==4?' selected':''}>Difference</option>`+
							`<option value="5" ${inst.bm==5?' selected':''}>Average</option>`+
							`<option value="6" ${inst.bm==6?' selected':''}>Multiply</option>`+
							`<option value="7" ${inst.bm==7?' selected':''}>Divide</option>`+
							`<option value="8" ${inst.bm==8?' selected':''}>Lighten</option>`+
							`<option value="9" ${inst.bm==9?' selected':''}>Darken</option>`+
							`<option value="10" ${inst.bm==10?' selected':''}>Screen</option>`+
							`<option value="11" ${inst.bm==11?' selected':''}>Overlay</option>`+
							`<option value="12" ${inst.bm==12?' selected':''}>Hard Light</option>`+
							`<option value="13" ${inst.bm==13?' selected':''}>Soft Light</option>`+
							`<option value="14" ${inst.bm==14?' selected':''}>Dodge</option>`+
							`<option value="15" ${inst.bm==15?' selected':''}>Burn</option>`+
							`<option value="16" ${inst.bm==16?' selected':''}>Stencil</option>`+
						`</select></div>`+
					`</div>`;
		let sndSim = `<div data-snd="si" class="lbl-l hide">Sound sim<br>`+
						`<div class="sel-p"><select class="sel-p" id="seg${i}si" onchange="setSi(${i})">`+
							`<option value="0" ${inst.si==0?' selected':''}>BeatSin</option>`+
							`<option value="1" ${inst.si==1?' selected':''}>WeWillRockYou</option>`+
							`<option value="2" ${inst.si==2?' selected':''}>10/13</option>`+
							`<option value="3" ${inst.si==3?' selected':''}>14/3</option>`+
						`</select></div>`+
					`</div>`;
		cn += `<div class="seg lstI ${i==s.mainseg && !simplifiedUI ? 'selected' : ''} ${exp ? "expanded":""}" id="seg${i}" data-set="${inst.set}">`+
				`<label class="check schkl ${smpl}">`+
					`<input type="checkbox" id="seg${i}sel" onchange="selSeg(${i})" ${inst.sel ? "checked":""}>`+
					`<span class="checkmark" title="Select"></span>`+
				`</label>`+
				`<div class="segname ${smpl}" onclick="selSegEx(${i})">`+
					`<i class="icons e-icon frz" id="seg${i}frz" title="(un)Freeze" onclick="event.preventDefault();tglFreeze(${i});">&#x${inst.frz ? (li.live && li.liveseg==i?'e410':'e0e8') : 'e325'};</i>`+
					(inst.n ? esc(inst.n) : "Segment "+i) +
					`<div class="pop hide" onclick="event.preventDefault();event.stopPropagation();">`+
						`<i class="icons g-icon" title="Set group" style="color:${cG};" onclick="this.nextElementSibling.classList.toggle('hide');">&#x278${String.fromCharCode(inst.set+"A".charCodeAt(0))};</i>`+
						`<div class="pop-c hide"><span style="color:var(--c-f);" onclick="setGrp(${i},0);">&#x278A;</span><span style="color:var(--c-r);" onclick="setGrp(${i},1);">&#x278B;</span><span style="color:var(--c-g);" onclick="setGrp(${i},2);">&#x278C;</span><span style="color:var(--c-l);" onclick="setGrp(${i},3);">&#x278D;</span></div>`+
					`</div> `+
					`<i class="icons edit-icon flr ${smpl}" id="seg${i}nedit" title="Edit" onclick="tglSegn(${i})">&#xe2c6;</i>`+
				`</div>`+
				`<i class="icons e-icon flr ${smpl}" id="sege${i}" onclick="expand(${i})">&#xe395;</i>`+
				(cfg.comp.segpwr ? segp : '') +
				`<div class="segin ${smpl}" id="seg${i}in">`+
					`<input type="text" class="ptxt" id="seg${i}t" autocomplete="off" maxlength=${li.arch=="esp8266"?32:64} value="${inst.n?esc(inst.n):""}" placeholder="Enter name..."/>`+
					`<table class="infot segt">`+
					`<tr>`+
						`<td>${isMSeg?'Start X':'Start LED'}</td>`+
						`<td>${isMSeg?(cfg.comp.seglen?"Width":"Stop X"):(cfg.comp.seglen?"LED count":"Stop LED")}</td>`+
						`<td>${isMSeg?'':'Offset'}</td>`+
					`</tr>`+
					`<tr>`+
						`<td><input class="segn" id="seg${i}s" type="number" min="0" max="${(isMSeg?mw:ledCount)-1}" value="${staX}" oninput="updateLen(${i})" onkeydown="segEnter(${i})"></td>`+
						`<td><input class="segn" id="seg${i}e" type="number" min="0" max="${(isMSeg?mw:ledCount)}" value="${stoX-(cfg.comp.seglen?staX:0)}" oninput="updateLen(${i})" onkeydown="segEnter(${i})"></td>`+
						`<td ${isMSeg?'style="text-align:revert;"':''}>${isMSeg?miXck+'<br>'+rvXck:''}<input class="segn ${isMSeg?'hide':''}" id="seg${i}of" type="number" value="${inst.of}" oninput="updateLen(${i})"></td>`+
					`</tr>`+
					(isMSeg ? '<tr><td>Start Y</td><td>'+(cfg.comp.seglen?'Height':'Stop Y')+'</td><td></td></tr>'+
					'<tr>'+
						'<td><input class="segn" id="seg'+i+'sY" type="number" min="0" max="'+(mh-1)+'" value="'+staY+'" oninput="updateLen('+i+')" onkeydown="segEnter('+i+')"></td>'+
						'<td><input class="segn" id="seg'+i+'eY" type="number" min="0" max="'+mh+'" value="'+(stoY-(cfg.comp.seglen?staY:0))+'" oninput="updateLen('+i+')" onkeydown="segEnter('+i+')"></td>'+
						'<td style="text-align:revert;">'+miYck+'<br>'+rvYck+'</td>'+
					'</tr>' : '') +
					`<tr>`+
						`<td>Grouping</td>`+
						`<td>Spacing</td>`+
						`<td></td>`+
					`</tr>`+
					`<tr>`+
						`<td><input class="segn" id="seg${i}grp" type="number" min="1" max="255" value="${inst.grp}" oninput="updateLen(${i})" onkeydown="segEnter(${i})"></td>`+
						`<td><input class="segn" id="seg${i}spc" type="number" min="0" max="255" value="${inst.spc}" oninput="updateLen(${i})" onkeydown="segEnter(${i})"></td>`+
						`<td><button class="btn btn-xs" title="Update" onclick="setSeg(${i})"><i class="icons btn-icon" id="segc${i}">&#xe390;</i></button></td>`+
					`</tr>`+
					`</table>`+
					`<div class="h bp" id="seg${i}len"></div>`+
					(li && (li.opt & 0x20) ? renderMods(i, isMSeg && stoY-staY>1 && stoX-staX>1, s.seg||[]) : '') +
					(!isMSeg ? rvXck : '') +
					(isMSeg&&stoY-staY>1&&stoX-staX>1 ? map2D : '') +
					(s.AudioReactive && s.AudioReactive.on ? "" : sndSim) +
					(!isMSeg ? `<label class="check revchkl" id="seg${i}lbtm">Mirror effect<input type="checkbox" id="seg${i}mi" onchange="setMi(${i})" ${inst.mi?"checked":""}><span class="checkmark"></span></label>` : '') +
					blend +
					`<div class="segtools">`+
						(isMSeg ? `<label class="check revchkl" id="seg${i}lbtm">Transpose<input type="checkbox" id="seg${i}tp" onchange="setTp(${i})" ${inst.tp?"checked":""}><span class="checkmark"></span></label>` : '') +
						`<div class="del">`+
							`<button class="btn btn-xs" id="segr${i}" title="Repeat until end" onclick="rptSeg(${i})"><i class="icons btn-icon">&#xe22d;</i></button>`+
							`<button class="btn btn-xs" id="segd${i}" title="Delete" onclick="delSeg(${i})"><i class="icons btn-icon">&#xe037;</i></button>`+
						`</div>`+
					`</div>`+
				`</div>`+
				(cfg.comp.segpwr ? '' : segp) +
			`</div>`;
	}

	hideTooltip();
	gId('segcont').innerHTML = cn;
	if (focusedModSlider) {
		let slider = gId(focusedModSlider);
		if (slider) slider.focus();
	}
	gId("segcont").classList.remove("hide");
	let noNewSegs = (lowestUnused >= maxSeg);
	resetUtil(noNewSegs);
	if (segCount === 0) return; // no segments to populate
	for (var i = 0; i <= lSeg; i++) {
		if (!gId(`seg${i}`)) continue;
		updateLen(i);
		updateTrail(gId(`seg${i}bri`));
		gId(`seg${i}`).querySelectorAll(".mod-sl").forEach(el => updateTrail(el));
		gId(`segr${i}`).classList.add("hide");
	}
	if (segCount < 2) {
		gId(`segd${lSeg}`).classList.add("hide"); // hide delete if only one segment
		if (parseInt(gId("seg0bri").value)==255 && gId("seg0pwr").classList.contains("act")) gId(`segp0`).classList.add("hide");
		// hide segment controls if there is only one segment in simplified UI
		if (simplifiedUI) gId("segcont").classList.add("hide");
	}
	if (!isM && !noNewSegs && (cfg.comp.seglen?parseInt(gId(`seg${lSeg}s`).value):0)+parseInt(gId(`seg${lSeg}e`).value)<ledCount) gId(`segr${lSeg}`).classList.remove("hide");
	gId('segutil2').style.display = (segCount > 1) ? "block":"none"; // rsbtn parent

	if (Array.isArray(li.maps) && li.maps.length>1) {
		let cont = `Ledmap:&nbsp;<select class="sel-sg" onchange="requestJson({'ledmap':parseInt(this.value)})">`;
		for (const k of li.maps) cont += `<option ${s.ledmap===k.id?"selected":""} value="${k.id}">${k.id==0?'Default':(k.n?esc(k.n):'ledmap'+k.id+'.json')}</option>`;
		cont += "</select></div>";
		gId("ledmap").innerHTML = cont;
		gId("ledmap").classList.remove('hide');
	} else {
		gId("ledmap").classList.add('hide');
	}
	tooltip("#Segments");
}

function populateEffects()
{
	var effects = eJson;
	var html = "";

	effects.shift(); // temporary remove solid
	for (let i = 0; i < effects.length; i++) {
		effects[i] = {
			id: effects[i][0],
			name:effects[i][1]
		};
	}
	effects.sort((a,b) => (a.name).localeCompare(b.name));
	effects.unshift({
		"id": 0,
		"name": "Solid"
	});

	for (let ef of effects) {
		// add slider and color control to setFX (used by requestjson)
		let id = ef.id;
		let nm = ef.name+" ";
		let fd = "";
		if (ef.name.indexOf("RSVD") < 0) {
			if (Array.isArray(fxdata) && fxdata.length>id) {
				if (fxdata[id].length==0) fd = ";;!;1"
				else fd = fxdata[id];
				let eP = (fd == '')?[]:fd.split(";"); // effect parameters
				let p = (eP.length<3 || eP[2]==='')?[]:eP[2].split(","); // palette data
				if (p.length>0 && (p[0] !== "" && !isNumeric(p[0]))) nm += "&#x1F3A8;";	// effects using palette
				let m = (eP.length<4 || eP[3]==='')?'1':eP[3]; // flags
				if (id == 0) m = ''; // solid has no flags
				if (m.length>0) {
					if (m.includes('0')) nm += "&#8226;"; // 0D effects (PWM & On/Off)
					if (m.includes('1')) nm += "&#8942;"; // 1D effects
					if (m.includes('2')) nm += "&#9638;"; // 2D effects
					if (m.includes('v')) nm += "&#9834;"; // volume effects
					if (m.includes('f')) nm += "&#9835;"; // frequency effects
				}
			}
			html += generateListItemHtml('fx',id,nm,'setFX','',fd);
		}
	}

	gId('fxlist').innerHTML=html;
}

function populatePalettes()
{
	lJson.shift(); // temporary remove default
	lJson.sort((a,b) => (a[1]).localeCompare(b[1]));
	lJson.unshift([0,"Default"]);

	var html = "";
	for (let pa of lJson) {
		html += generateListItemHtml(
			'palette',
			pa[0],
			pa[1],
			'setPalette',
			`<div class="lstIprev" style="${genPalPrevCss(pa[0])}"></div>`
		);
	}
	gId('pallist').innerHTML=html;
	// append usermod palettes (fixed ID space: 255 down to 201)
	let li = lastinfo;
	if (!isEmpty(li) && li.umpalcount && li.umpalnames) {
		for (let j = 0; j < li.umpalcount; j++) {
			let div = d.createElement("div");
			gId('pallist').appendChild(div);
			div.outerHTML = generateListItemHtml(
				'palette',
				255-j,
				li.umpalnames[j],
				'setPalette',
				`<div class="lstIprev" style="${genPalPrevCss(255-j)}"></div>`
			);
		}
	}
	// append user custom palettes (fixed ID space: 200 down to FIXED_PALETTE_COUNT+1)
	if (!isEmpty(li) && li.cpalcount) {
		for (let j = 0; j < li.cpalcount; j++) {
			const id = 200 - j;
			const pd = palettesData[id];
			if (pd && pd.length === 16 && pd.every(e => e[1] === 128 && e[2] === 128 && e[3] === 128)) continue; // skip gray gap-placeholder entries
			let div = d.createElement("div");
			gId('pallist').appendChild(div);
			div.outerHTML = generateListItemHtml(
				'palette',
				id,
				'~ Custom '+j+' ~',
				'setPalette',
				`<div class="lstIprev" style="${genPalPrevCss(id)}"></div>`
			);
		}
	}
	updateSelectedPalette(selectedPal); // update selection after adding usermod and custom palettes
}

function redrawPalPrev()
{
	d.querySelectorAll('#pallist .lstI').forEach((pal,i) =>{
		let lP = pal.querySelector('.lstIprev');
		if (lP) {
			lP.style = genPalPrevCss(pal.dataset.id);
		}
	});
}

function genPalPrevCss(id)
{
	if (!palettesData) return;

	var paletteData = palettesData[id];

	if (!paletteData) return 'display: none';

	// We need at least two colors for a gradient
	if (paletteData.length == 1) {
		paletteData[1] = paletteData[0];
		if (Array.isArray(paletteData[1])) {
			paletteData[1][0] = 255;
		}
	}

	var gradient = [];
	paletteData.forEach((e,j) => {
		let r, g, b;
		let index = false;
		if (Array.isArray(e)) {
			index = Math.round(e[0]/255*100);
			r = e[1];
			g = e[2];
			b = e[3];
		} else if (e == 'r') {
			r = Math.random() * 255;
			g = Math.random() * 255;
			b = Math.random() * 255;
		} else {
			let i = e[1] - 1;
			var cd = gId('csl').children;
			r = parseInt(cd[i].dataset.r);
			g = parseInt(cd[i].dataset.g);
			b = parseInt(cd[i].dataset.b);
		}
		if (index === false) {
			index = Math.round(j / paletteData.length * 100);
		}
		gradient.push(`rgb(${r},${g},${b}) ${index}%`);
	});

	return `background: linear-gradient(to right,${gradient.join()});`;
}

function generateListItemHtml(listName, id, name, clickAction, extraHtml = '', effectPar = '')
{
	return `<div class="lstI${id==0?' sticky':''}" data-id="${id}" ${effectPar===''?'':'data-opt="'+effectPar+'" '}onClick="${clickAction}(${id})">`+
		`<label title="(${id})" class="radio schkl" onclick="event.preventDefault()">`+ // (#1984)
			`<input type="radio" value="${id}" name="${listName}">`+
			`<span class="radiomark"></span>`+
			`<div class="lstIcontent">`+
				`<span class="lstIname">${name}</span>`+
			`</div>`+
		`</label>`+
		extraHtml +
	`</div>`;
}

function btype(b)
{
	switch (b) {
		case 2:
		case 32: return "ESP32";
		case 3:
		case 33: return "ESP32-S2";
		case 4:
		case 34: return "ESP32-S3";
		case 5:
		case 35: return "ESP32-C3";
		case 39: return "ESP32-C6";
		case 40: return "ESP32-C61";
		case 41: return "ESP32-C5";
		case 42:
		case 43: return "ESP32-P4";
		case 1:
		case 82: return "ESP8266";
	}
	return "?";
}

function bname(o)
{
	if (o.name=="WLED") return o.ip;
	return esc(o.name);
}

function populateNodes(i,n)
{
	var cn="";
	var urows="";
	var nnodes = 0;
	if (n.nodes) {
		n.nodes.sort((a,b) => (a.name).localeCompare(b.name));
		for (var o of n.nodes) {
			if (o.name) {
				let onoff = `<i class="icons e-icon flr ${o.type&0x80?'':'off'}" onclick="rmtTgl('${o.ip}',this);"">&#xe08f;</i>`;
				var url = `<a class="btn" title="${o.ip}" href="http://${o.ip}">${bname(o)}${o.vid<2307130?'':onoff}</a>`;
				urows += inforow(url,`${btype(o.type&0x7F)}<br><i>${o.vid==0?"N/A":o.vid}</i>`);
				nnodes++;
			}
		}
	}
	if (i.ndc < 0) cn += `Instance List is disabled.`;
	else if (nnodes == 0) cn += `No other instances found.`;
	cn += `<table>
	${inforow("Current instance:",esc(i.name))}
	${urows}
	</table>`;
	gId('kn').innerHTML = cn;
}

function loadNodes()
{
	fetch(getURL('/json/nodes'), {
		method: 'get'
	})
	.then((res)=>{
		if (!res.ok) showToast('Could not load Node list!', true);
		return res.json();
	})
	.then((json)=>{
		clearErrorToast(100);
		populateNodes(lastinfo, json);
	})
	.catch((e)=>{
		showToast(e, true);
	});
}

// update the 'sliderdisplay' background div of a slider for a visual indication of slider position
function updateTrail(e)
{
	if (e==null) return;
	let sd = e.parentNode.getElementsByClassName('sliderdisplay')[0];
	if (sd && getComputedStyle(sd).getPropertyValue("--bg").trim() !== "none") { // trim() for Safari
		var max = e.hasAttribute('max') ? e.attributes.max.value : 255;
		var perc = Math.round(e.value * 100 / max);
		if (perc < 50) perc += 2;
		var val = `linear-gradient(90deg, var(--bg) ${perc}%, var(--c-6) ${perc}%)`;
		sd.style.backgroundImage = val;
	}
	var b = e.parentNode.parentNode.getElementsByTagName('output')[0];
	if (b) b.innerHTML = e.value;
}

// rangetouch slider function
function toggleBubble(e)
{
	var b = e.target.parentNode.parentNode.getElementsByTagName('output')[0];
	b.classList.toggle('sliderbubbleshow');
}

// updates segment length upon input of segment values
function updateLen(s)
{
	if (!gId(`seg${s}s`)) return;
	var start = parseInt(gId(`seg${s}s`).value);
	var stop = parseInt(gId(`seg${s}e`).value) + (cfg.comp.seglen?start:0);
	var len = stop - start;
	let sY = gId(`seg${s}sY`);
	let eY = gId(`seg${s}eY`);
	let sX = gId(`seg${s}s`);
	let eX = gId(`seg${s}e`);
	let of = gId(`seg${s}of`);
	let mySH = gId("mkSYH");
	let mySD = gId("mkSYD");
	if (isM) {
		// do we have 1D segment *after* the matrix?
		if (start >= mw*mh && s > 0) {
			if (sY) { sY.value = 0; sY.max = 0; sY.min = 0; }
			if (eY) { eY.value = 1; eY.max = 1; eY.min = 0; }
			sX.min = mw*mh; sX.max = ledCount-1;
			eX.min = mw*mh+1; eX.max = ledCount;
			if (mySH) mySH.classList.add("hide");
			if (mySD) mySD.classList.add("hide");
			if (of) of.classList.remove("hide");
		} else {
			// matrix setup
			if (mySH) mySH.classList.remove("hide");
			if (mySD) mySD.classList.remove("hide");
			if (of) of.classList.add("hide");
			let startY = parseInt(sY.value);
			let stopY = parseInt(eY.value) + (cfg.comp.seglen?startY:0);
			len *= (stopY-startY);
			let tPL = gId(`seg${s}lbtm`);
			if (stop-start>1 && stopY-startY>1) {
				// 2D segment
				if (tPL) tPL.classList.remove('hide'); // unhide transpose checkbox
				let sE = gId('fxlist').querySelector(`.lstI[data-id="${selectedFx}"]`);
				if (sE) {
					let sN = sE.querySelector(".lstIname").innerText;
					let seg = gId(`seg${s}map2D`);
					if (seg) {
						if(sN.indexOf("\u25A6")<0) seg.classList.remove('hide'); // unhide mapping for 1D effects (| in name)
						else seg.classList.add('hide');	// hide mapping otherwise
					}
				}
			} else {
				// 1D segment in 2D set-up
				if (tPL) {
					tPL.classList.add('hide'); // hide transpose checkbox
					gId(`seg${s}tp`).checked = false;	// and uncheck it
				}
			}
		}
	}
	var out = "(delete)";
	if (len > 1) {
		out = `${len} LEDs`;
	} else if (len == 1) {
		out = "1 LED";
	}

	if (gId(`seg${s}grp`) != null)
	{
		var grp = parseInt(gId(`seg${s}grp`).value);
		var spc = parseInt(gId(`seg${s}spc`).value);
		if (grp == 0) grp = 1;
		var virt = Math.ceil(len/(grp + spc));
		if (!isNaN(virt) && (grp > 1 || spc > 0)) out += ` (${virt} virtual)`;
	}
	if (isM && start >= mw*mh) out += " [strip]";

	gId(`seg${s}len`).innerHTML = out;
}

// updates background color of currently selected preset
function updatePA()
{
	let ps;
	ps = gEBCN("pres"); for (let p of ps) p.classList.remove('selected');
	ps = gEBCN("psts"); for (let p of ps) p.classList.remove('selected');
	if (currentPreset > 0) {
		var acv = gId(`p${currentPreset}o`);
		if (acv /*&& !acv.classList.contains('expanded')*/) {
			acv.classList.add('selected');
			/*
			// scroll selected preset into view (on WS refresh)
			acv.scrollIntoView({
				behavior: 'smooth',
				block: 'center'
			});
			*/
		}
		acv = gId(`p${currentPreset}qlb`);
		if (acv) acv.classList.add('selected');
	}
}

function updateUI()
{
	gId('buttonPower').className = (isOn) ? 'active':'';
	gId('buttonNl').className = (nlA) ? 'active':'';
	gId('buttonSync').className = (syncSend) ? 'active':'';

	updateSelectedFx();
	updateSelectedPalette(selectedPal); // must be after updateSelectedFx() to un-hide color slots for * palettes

	updateTrail(gId('sliderBri'));
	updateTrail(gId('sliderSpeed'));
	updateTrail(gId('sliderIntensity'));

	updateTrail(gId('sliderC1'));
	updateTrail(gId('sliderC2'));
	updateTrail(gId('sliderC3'));

	if (hasRGB) {
		updateTrail(gId('sliderR'));
		updateTrail(gId('sliderG'));
		updateTrail(gId('sliderB'));
	}
	if (hasWhite) updateTrail(gId('sliderW'));

	var ccfg = cfg.comp.colors;
	gId('wwrap').style.display   = (hasWhite) ? "block":"none";               // white channel
	gId('wbal').style.display    = (hasCCT) ? "block":"none";                 // white balance
	gId('hexw').style.display    = (ccfg.hex) ? "block":"none";               // HEX input
	gId('picker').style.display  = (hasRGB && ccfg.picker) ? "block":"none";  // color picker wheel
	gId('hwrap').style.display   = (hasRGB && !ccfg.picker) ? "block":"none"; // hue slider
	gId('swrap').style.display   = (hasRGB && !ccfg.picker) ? "block":"none"; // saturation slider
	gId('vwrap').style.display   = (hasRGB) ? "block":"none";                 // brightness (value) slider
	gId('kwrap').style.display   = (hasRGB && !hasCCT) ? "block":"none";      // Kelvin slider
	gId('rgbwrap').style.display = (hasRGB && ccfg.rgb) ? "block":"none";     // RGB sliders
	gId('qcs-w').style.display   = (hasRGB && ccfg.quick) ? "block":"none";   // quick selection
	//gId('csl').style.display     = (hasRGB || hasWhite) ? "block":"none";     // color selectors (hide for On/Off bus)
	//gId('palw').style.display    = (hasRGB) ? "inline-block":"none";          // palettes are shown/hidden in setEffectParameters()

	updatePA();
	updatePSliders();
}

function updateSelectedPalette(s)
{
	var parent = gId('pallist');
	var selPaletteInput = parent.querySelector(`input[name="palette"][value="${s}"]`);
	if (selPaletteInput) selPaletteInput.checked = true;

	var selElement = parent.querySelector('.selected');
	if (selElement) selElement.classList.remove('selected');

	var selectedPalette = parent.querySelector(`.lstI[data-id="${s}"]`);
	if (!selectedPalette) return; // palette not yet loaded (custom palette on initial load)
	selectedPalette.classList.add('selected');

	// Display selected palette name on button in simplified UI
	let selectedName = selectedPalette.querySelector(".lstIname").innerText;
	if (simplifiedUI) {
		gId("palwbtn").innerText = "Palette: " + selectedName;
	}

	// in case of special palettes (* Colors...), force show color selectors (if hidden by effect data)
	let cd = gId('csl').children; // color selectors
	if (s > 1 && s < 6) {
		cd[0].classList.remove('hide'); // * Color 1
		if (s > 2) cd[1].classList.remove('hide'); // * Color 1 & 2
		if (s > 3) cd[2].classList.remove('hide'); // all colors
	} else {
		for (let i of cd) if (i.dataset.hide == '1') i.classList.add('hide');
	}
}

function updateSelectedFx()
{
	var parent = gId('fxlist');
	var selEffectInput = parent.querySelector(`input[name="fx"][value="${selectedFx}"]`);
	if (selEffectInput) selEffectInput.checked = true;

	var selElement = parent.querySelector('.selected');
	if (selElement) {
		selElement.classList.remove('selected');
		selElement.style.bottom = null; // remove element style added in slider handling
	}

	var selectedEffect = parent.querySelector(`.lstI[data-id="${selectedFx}"]`);
	if (selectedEffect) {
		selectedEffect.classList.add('selected');
		setEffectParameters(selectedFx);
		// hide non-0D effects if segment only has 1 pixel (0D)
		parent.querySelectorAll('.lstI').forEach((fx)=>{
			let ds = fx.dataset;
			if (ds.opt) {
				let opts = ds.opt.split(";");
				if (ds.id>0) {
					if (segLmax==0) fx.classList.add('hide'); // none of the segments selected (hide all effects)
					else {
						if ((segLmax==1 && (!opts[3] || opts[3].indexOf("0")<0)) || (!has2D && opts[3] && ((opts[3].indexOf("2")>=0 && opts[3].indexOf("1")<0)))) fx.classList.add('hide');
						else fx.classList.remove('hide');
					}
				}
			}
		});
		var selectedName = selectedEffect.querySelector(".lstIname").innerText;

		// Display selected effect name on button in simplified UI
		let selectedNameOnlyAscii = selectedName.replace(/[^\x00-\x7F]/g, "");
		if (simplifiedUI) {
			gId("fxbtn").innerText = "Effect: " + selectedNameOnlyAscii;
		}

		// hide 2D mapping and/or sound simulation options
		gId("segcont").querySelectorAll(`div[data-map="map2D"]`).forEach((seg)=>{
			if (selectedName.indexOf("\u25A6")<0) seg.classList.remove('hide'); else seg.classList.add('hide');
		});
		gId("segcont").querySelectorAll(`div[data-snd="si"]`).forEach((seg)=>{
			if (selectedName.indexOf("\u266A")<0 && selectedName.indexOf("\u266B")<0) seg.classList.add('hide'); else seg.classList.remove('hide'); // also "♫ "?
		});
	}
}

function displayRover(i,s)
{
	gId('rover').style.transform = (i.live && s.lor == 0 && i.liveseg<0) ? "translateY(0px)":"translateY(100%)";
	var sour = i.lip ? i.lip:""; if (sour.length > 2) sour = " from " + sour;
	gId('lv').innerHTML = `WLED is receiving live ${i.lm} data${sour}`;
	gId('roverstar').style.display = (i.live && s.lor) ? "block":"none";
}

function cmpP(a, b)
{
	if (cfg.comp.idsort || !a[1].n) return (parseInt(a[0]) > parseInt(b[0]));
	// sort playlists first, followed by presets with characters and last presets with special 1st character
	const c = a[1].n.charCodeAt(0);
	const d = b[1].n.charCodeAt(0);
	if ((c>47 && c<58) || (c>64 && c<91) || (c>96 && c<123) || c>255) x = '='; else x = '>';
	if ((d>47 && d<58) || (d>64 && d<91) || (d>96 && d<123) || d>255) y = '='; else y = '>';
	const n = (a[1].playlist ? '<' : x) + a[1].n;
	return n.localeCompare((b[1].playlist ? '<' : y) + b[1].n, undefined, {numeric: true});
}

function makeWS() {
	if (ws || lastinfo.ws < 0) return;
	let url = loc ? getURL('/ws').replace("http","ws") : "ws://"+window.location.hostname+"/ws";
	ws = new WebSocket(url);
	ws.binaryType = "arraybuffer";
	ws.onmessage = (e)=>{
		if (e.data instanceof ArrayBuffer) return; // liveview packet
		var json = JSON.parse(e.data);
		if (json.leds) return; // JSON liveview packet
		clearTimeout(jsonTimeout);
		jsonTimeout = null;
		lastUpdate = new Date();
		clearErrorToast();
		gId('connind').style.backgroundColor = "var(--c-l)";
		// json object should contain json.info AND json.state (but may not)
		var i = json.info;
		if (i) {
			parseInfo(i);
			if (isInfo) populateInfo(i);
		} else
			i = lastinfo;
		var s = json.state ? json.state : json;
		displayRover(i, s);
		readState(s);
	};
	ws.onclose = (e)=>{
		gId('connind').style.backgroundColor = "var(--c-r)";
		if (wsRpt++ < 10) setTimeout(makeWS,wsRpt * 200); // retry WS connection
		ws = null;
	}
	ws.onopen = (e)=>{
		//ws.send("{'v':true}"); // unnecessary (https://github.com/wled/WLED/blob/master/wled00/ws.cpp#L18)
		wsRpt = 0;
		reqsLegal = true;
	}
}

function readState(s,command=false)
{
	if (!s) return false;
	if (s.success) return true; // no data to process

	isOn = s.on;
	gId('sliderBri').value = s.bri;
	nlA = s.nl.on;
	nlDur = s.nl.dur;
	nlTar = s.nl.tbri;
	nlFade = s.nl.fade;
	syncSend = s.udpn.send;
	if (s.pl<0)	currentPreset = s.ps;
	else currentPreset = s.pl;

	tr = s.transition;
	gId('tt').value = tr/10;
	const bsSel = gId('bs');
	bsSel.value = s.bs || 0; // assign blending style
	if (!bsSel.value) bsSel.value = 0; // fall back to Fade if option does not exist
	if (tr===0) gId('bsp').classList.add('hide')
	else gId('bsp').classList.remove('hide')

	populateSegments(s);
	hasRGB = hasWhite = hasCCT = has2D = false;
	segLmax = 0; // reset max selected segment length
	let i = {};
	// determine light capabilities from selected segments
	for (let seg of (s.seg||[])) {
		let w  = (seg.stop - seg.start);
		let h  = seg.stopY ? (seg.stopY - seg.startY) : 1;
		let lc = seg.lc;
		if (w*h > segLmax) segLmax = w*h;
		if (seg.sel) {
			if (isEmpty(i) || (i.id == s.mainseg && !i.sel)) i = seg; // get first selected segment (and replace mainseg if it is not selected)
			hasRGB   |= !!(lc & 0x01);
			hasWhite |= !!(lc & 0x02);
			hasCCT   |= !!(lc & 0x04);
			has2D    |= w > 1 && h > 1;
		} else if (isEmpty(i) && seg.id == s.mainseg) i = seg; // assign mainseg if no segments are selected
	}
	if (isEmpty(i)) {
		showToast('No segments!', true);
		updateUI();
		return true;
	} else if (i.id == s.mainseg) {
		// fallback if no segments are selected but we have mainseg
		hasRGB   |= !!(i.lc & 0x01);
		hasWhite |= !!(i.lc & 0x02);
		hasCCT   |= !!(i.lc & 0x04);
		has2D    |= (i.stop - i.start) > 1 && (i.stopY ? (i.stopY - i.startY) : 1) > 1;
	}

	var cd = gId('csl').querySelectorAll("button");
	for (let e = cd.length-1; e >= 0; e--) {
		cd[e].dataset.r = i.col[e][0];
		cd[e].dataset.g = i.col[e][1];
		cd[e].dataset.b = i.col[e][2];
		if (hasWhite || (!hasRGB && !hasWhite)) { cd[e].dataset.w = i.col[e][3]; }
		setCSL(cd[e]);
	}
	selectSlot(csel);
	if (i.cct != null && i.cct>=0) gId("sliderA").value = i.cct;

	gId('sliderSpeed').value = i.sx;
	gId('sliderIntensity').value = i.ix;
	gId('sliderC1').value  = i.c1 ? i.c1 : 0;
	gId('sliderC2').value  = i.c2 ? i.c2 : 0;
	gId('sliderC3').value  = i.c3 ? i.c3 : 0;
	gId('checkO1').checked = !(!i.o1);
	gId('checkO2').checked = !(!i.o2);
	gId('checkO3').checked = !(!i.o3);

	if (s.error && s.error != 0) {
		var errstr = "";
		switch (s.error) {
			case  1:
				errstr = "Denied!";
				break;
			case  3:
				errstr = "Buffer locked!";
				break;
			case  7:
				errstr = "No RAM for buffer!";
				break;
			case  8:
				errstr = "Effect RAM depleted!";
				break;
			case  9:
				errstr = "JSON parsing error!";
				break;
			case 10:
				errstr = "Could not mount filesystem!";
				break;
			case 11:
				errstr = "Not enough space to save preset!";
				break;
			case 12:
				errstr = "Preset not found.";
				break;
			case 13:
				errstr = "Missing ir.json.";
				break;
			case 19:
				errstr = "A filesystem error has occured.";
				break;
// error code from WLEDMM - not supported yet
//			case 33:
//				errstr = "Low Memory (generic RAM).";
//		  break;
//			case 34:
//				errstr = "Low Memory (effect data).";
//		  break;
//			case 35:
//				errstr = "Low Memory (WS data).";
//		  break;
//			case 36:
//				errstr = "Low Memory (oappend buffer).";
//		  break;
//			case 37:
//				errstr = "no memory for LEDs buffer.";
//		  break;
			case 90:
				errstr = "Unexpected Restart.";
		  break;
			case 91:
				errstr = "Brownout Restart.";
		  break;
			case 100:
				errstr = "Please reboot WLED to activate changed settings.";
		  break;
			case 101:
				errstr = "Please switch your device off and back on.";
		  break;
		}
		showToast(((s.error<100) ? 'Error ': 'Note ') + s.error + ": " + errstr, true);  // show "please restart" as a note, all others as errors
	}

	selectedPal = i.pal;
	selectedFx = i.fx;
	redrawPalPrev(); // if any color changed (random palette did at least)
	updateUI();
	return true;
}

// control HTML elements for Slider and Color Control (original ported form WLED-SR)
// Technical notes
// ===============
// If an effect name is followed by an @, slider and color control is effective.
// If not effective then:
//      - For AC effects (id<128) 2 sliders and 3 colors and the palette will be shown
//      - For SR effects (id>128) 5 sliders and 3 colors and the palette will be shown
// If effective (@)
//      - a ; separates slider controls (left) from color controls (middle) and palette control (right)
//      - if left, middle or right is empty no controls are shown
//      - a , separates slider controls (max 5) or color controls (max 3). Palette has only one value
//      - a ! means that the default is used.
//             - For sliders: Effect speeds, Effect intensity, Custom 1, Custom 2, Custom 3
//             - For colors: Fx color, Background color, Custom
//             - For palette: prompt for color palette OR palette ID if numeric (will hide palette selection)
//
// Note: If palette is on and no colors are specified 1,2 and 3 is shown in each color circle.
//       If a color is specified, the 1,2 or 3 is replaced by that specification.
// Note: Effects can override default pattern behaviour
//       - FadeToBlack can override the background setting
//       - Defining SEGCOL(<i>) can override a specific palette using these values (e.g. Color Gradient)
function setEffectParameters(idx)
{
	if (!(Array.isArray(fxdata) && fxdata.length>idx)) return;
	var controlDefined = fxdata[idx].length;
	var effectPar = fxdata[idx];
	var effectPars = (effectPar == '')?[]:effectPar.split(";");
	var slOnOff = (effectPars.length==0 || effectPars[0]=='')?[]:effectPars[0].split(",");
	var coOnOff = (effectPars.length<2  || effectPars[1]=='')?[]:effectPars[1].split(",");
	var paOnOff = (effectPars.length<3  || effectPars[2]=='')?[]:effectPars[2].split(",");

	// set html slider items on/off
	d.querySelectorAll("#sliders .sliderwrap").forEach((slider, i)=>{
		let text = slider.getAttribute("title");
		if ((!controlDefined && i<((idx<128)?2:nSliders)) || (slOnOff.length>i && slOnOff[i]!="")) {
			if (slOnOff.length>i && slOnOff[i]!="!") text = slOnOff[i];
			// restore overwritten default tooltips
			if (i<2 && slOnOff[i]==="!") text = i==0 ? "Effect speed" : "Effect intensity";
			slider.setAttribute("title", text);
			slider.parentElement.classList.remove('hide');
		} else
			slider.parentElement.classList.add('hide');
	});

	if (slOnOff.length > 5) { // up to 3 checkboxes
		gId('fxopt').classList.remove('fade');
		d.querySelectorAll("#sliders .ochkl").forEach((check, i)=>{
			let text = check.getAttribute("title");
			if (5+i<slOnOff.length && slOnOff[5+i]!=='') {
				if (slOnOff.length>5+i && slOnOff[5+i]!="!") text = slOnOff[5+i];
				check.setAttribute("title", text);
				check.classList.remove('hide');
			} else
				check.classList.add('hide');
		});
	} else gId('fxopt').classList.add('fade');

	// set the bottom position of selected effect (sticky) as the top of sliders div
	function setSelectedEffectPosition() {
		if (simplifiedUI) return;
		let top = parseInt(getComputedStyle(gId("sliders")).height);
		top += 5;
		let sel = d.querySelector('#fxlist .selected');
		if (sel) sel.style.bottom = top + "px"; // we will need to remove this when unselected (in setFX())
	}

	setSelectedEffectPosition();
	if (_selFxInterval) clearInterval(_selFxInterval);
	_selFxInterval = setInterval(setSelectedEffectPosition,750);
	// set html color items on/off
	var cslLabel = '';
	var sep = '';
	var cslCnt = 0, oCsel = csel;
	d.querySelectorAll("#csl button").forEach((e,i)=>{
		var btn = gId("csl" + i);
		// if no controlDefined or coOnOff has a value
		if (coOnOff.length>i && coOnOff[i] != "") {
			btn.classList.remove('hide');
			btn.dataset.hide = 0;
			if (coOnOff[i] != "!") {
				var abbreviation = coOnOff[i].substr(0,2);
				btn.innerHTML = abbreviation;
				if (abbreviation != coOnOff[i]) {
					cslLabel += sep + abbreviation + '=' + coOnOff[i];
					sep = ', ';
				}
			}
			else if (i==0) btn.innerHTML = "Fx";
			else if (i==1) btn.innerHTML = "Bg";
			else btn.innerHTML = "Cs";
			if (!cslCnt || oCsel==i) selectSlot(i); // select 1st displayed slot or old one
			cslCnt++;
		} else if (!controlDefined) { // if no controls then all buttons should be shown for color 1..3
			btn.classList.remove('hide');
			btn.dataset.hide = 0;
			btn.innerHTML = `${i+1}`;
			if (!cslCnt || oCsel==i) selectSlot(i); // select 1st displayed slot or old one
			cslCnt++;
		} else {
			btn.classList.add('hide');
			btn.dataset.hide = 1;
			btn.innerHTML = `${i+1}`; // name hidden buttons 1..3 for * palettes
		}
	});
	gId("cslLabel").innerHTML = cslLabel;
	if (cslLabel!=="") gId("cslLabel").classList.remove("hide");
	else               gId("cslLabel").classList.add("hide");

	// set palette on/off
	var palw = gId("palw"); // wrapper
	var pall = gId("pall");	// label
	var icon = '<i class="icons sel-icon" onclick="tglHex()">&#xe2b3;</i> ';
	var text = 'Color palette';
	// if not controlDefined or palette has a value
	if (hasRGB && ((!controlDefined) || (paOnOff.length>0 && paOnOff[0]!="" && isNaN(paOnOff[0])))) {
		palw.style.display = "inline-block";
		if (paOnOff.length>0 && paOnOff[0].indexOf("=")>0) {
			// embeded default values
			var dPos = paOnOff[0].indexOf("=");
			var v = Math.max(0,Math.min(255,parseInt(paOnOff[0].substr(dPos+1))));
			paOnOff[0] = paOnOff[0].substring(0,dPos);
		}
		if (paOnOff.length>0 && paOnOff[0] != "!") text = paOnOff[0];
	} else {
		// disable palette list
		text += ' not used';
		palw.style.display = "none";
		// Close palette dialog if not available
		if (palw.lastElementChild.tagName == "DIALOG") {
			palw.lastElementChild.close();
		}
	}
	pall.innerHTML = icon + text;
	// not all color selectors shown, hide palettes created from color selectors
	// NOTE: this will disallow user to select "* Color ..." palettes which may be undesirable in some cases or for some users
	//for (let e of (gId('pallist').querySelectorAll('.lstI')||[])) {
	//	let fltr = "* C";
	//	if (cslCnt==1 && csel==0) fltr = "* Colors";
	//	else if (cslCnt==2) fltr = "* Colors Only";
	//	if (cslCnt < 3 && e.querySelector('.lstIname').innerText.indexOf(fltr)>=0) e.classList.add('hide'); else e.classList.remove('hide');
	//}
}

var jsonTimeout;
var reqsLegal = false;
async function requestJson(command=null, retry=0) {
	return new Promise((resolve, reject) => {
		gId('connind').style.backgroundColor = "var(--c-y)";
		if (command && !reqsLegal) {resolve(); return;}
		if (!jsonTimeout) jsonTimeout = setTimeout(()=>{if (ws) ws.close(); ws=null; showErrorToast()}, 3000);

		var useWs = (ws && ws.readyState === WebSocket.OPEN);
		var req = null;
		if (command) {
			command.v = true;
			command.time = Math.floor(Date.now() / 1000);
			var t = gId('tt');
			if (t && t.validity.valid && command.transition==null) {
				var tn = parseInt(t.value*10);
				if (tn != tr) command.transition = tn;
			}
			req = JSON.stringify(command);
			if (req.length > 1340) useWs = false;
			if (req.length > 500 && lastinfo && lastinfo.arch == "esp8266") useWs = false;
		}

		if (useWs) {
			ws.send(req?req:'{"v":true}');
			resolve();
			return;
		}

		fetch(getURL('/json/si'), {
			method: command ? 'post' : 'get',
			headers: {"Content-Type": "application/json; charset=UTF-8"},
			body: req
		})
		.then(res => {
			clearTimeout(jsonTimeout);
			jsonTimeout = null;
			return res.ok ? res.json() : Promise.reject();
		})
		.then(json => {
			lastUpdate = new Date();
			clearErrorToast(3000);
			gId('connind').style.backgroundColor = "var(--c-g)";
			if (!json) { showToast('Empty response', true); resolve(); return; }
			if (json.success) {resolve(); return;}
			if (json.info) {
				parseInfo(json.info);
				if (isInfo) populateInfo(json.info);
				if (simplifiedUI) simplifyUI();
			}
			var s = json.state ? json.state : json;
			readState(s);

			reqsLegal = true;
			resolve();
		})
		.catch((e)=>{
			if (retry<10) {
				setTimeout(() => requestJson(command,retry+1).then(resolve).catch(reject), retry*50);
			} else {
				showToast(e, true);
				resolve();
			}
		});
	});
}

function togglePower()
{
	isOn = !isOn;
	var obj = {"on": isOn};
	if (isOn && lastinfo && lastinfo.live && lastinfo.liveseg>=0) {
		obj.live = false;
		obj.seg = [];
		obj.seg[0] = {"id": lastinfo.liveseg, "frz": false};
	}
	if (cfg.comp.on >0 &&  isOn) obj = {"ps": cfg.comp.on }; // don't use setPreset()
	if (cfg.comp.off>0 && !isOn) obj = {"ps": cfg.comp.off}; // don't use setPreset()
	requestJson(obj);
}

function toggleNl()
{
	nlA = !nlA;
	if (nlA)
	{
		showToast(`Timer active. Your light will turn ${nlTar > 0 ? "on":"off"} ${nlMode ? "over":"after"} ${nlDur} minutes.`);
	} else {
		showToast('Timer deactivated.');
	}
	var obj = {"nl": {"on": nlA}};
	requestJson(obj);
}

function toggleSync()
{
	syncSend = !syncSend;
	if (syncSend) showToast('Other lights in the network will now sync to this one.');
	else showToast('This light and other lights in the network will no longer sync.');
	var obj = {"udpn": {"send": syncSend}};
	//if (syncTglRecv) obj.udpn.recv = syncSend;
	requestJson(obj);
}

function toggleLiveview()
{
	if (isInfo && isM) toggleInfo();
	if (isNodes && isM) toggleNodes();
	isLv = !isLv;
	let wsOn = ws && ws.readyState === WebSocket.OPEN;

	var lvID = "liveview";
	if (isM && wsOn) {
		lvID += "2D";
		if (isLv) gId('klv2D').innerHTML = `<iframe id="${lvID}" src="about:blank"></iframe>`;
		gId('mlv2D').style.transform = (isLv) ? "translateY(0px)":"translateY(100%)";
	}

	gId(lvID).style.display = (isLv) ? "block":"none";
	gId(lvID).src = (isLv) ? getURL("/" + lvID + ((wsOn) ? "?ws":"")):"about:blank";
	gId('buttonSr').classList.toggle("active");
	if (!isLv && wsOn) ws.send('{"lv":false}');
	size();
}

function toggleInfo()
{
	if (isNodes) toggleNodes();
	if (isLv && isM) toggleLiveview();
	isInfo = !isInfo;
	if (isInfo) requestJson();
	gId('info').style.transform = (isInfo) ? "translateY(0px)":"translateY(100%)";
	gId('buttonI').className = (isInfo) ? "active":"";
}

function toggleNodes()
{
	if (isInfo) toggleInfo();
	if (isLv && isM) toggleLiveview();
	isNodes = !isNodes;
	if (isNodes) loadNodes();
	gId('nodes').style.transform = (isNodes) ? "translateY(0px)":"translateY(100%)";
	gId('buttonNodes').className = (isNodes) ? "active":"";
}

function makeSeg()
{
	var ns = 0, ct = isM ? mw : ledCount;
	var lu = lowestUnused;
	let li = lastinfo;
	if (lu > 0) {
		let xend = parseInt(gId(`seg${lu -1}e`).value,10) + (cfg.comp.seglen?parseInt(gId(`seg${lu -1}s`).value,10):0);
		if (isM) {
			ns = 0;
		} else {
			if (xend < ledCount) ns = xend;
			ct -= cfg.comp.seglen?ns:0;
		}
	}
	gId('segutil').scrollIntoView({
		behavior: 'smooth',
		block: 'start',
	});
	var cn = `<div class="seg lstI expanded">`+
		`<div class="segin">`+
			`<input class="ptxt show" type="text" id="seg${lu}t" autocomplete="off" maxlength=32 value="" placeholder="New segment ${lu}"/>`+
			`<table class="segt">`+
				`<tr>`+
					`<td width="38%">${isM?'Start X':'Start LED'}</td>`+
					`<td width="38%">${isM?(cfg.comp.seglen?"Width":"Stop X"):(cfg.comp.seglen?"LED count":"Stop LED")}</td>`+
				`</tr>`+
				`<tr>`+
					`<td><input class="segn" id="seg${lu}s" type="number" min="0" max="${isM?mw-1:ledCount-1}" value="${ns}" oninput="updateLen(${lu})" onkeydown="segEnter(${lu})"></td>`+
					`<td><input class="segn" id="seg${lu}e" type="number" min="0" max="${ct}" value="${ct}" oninput="updateLen(${lu})" onkeydown="segEnter(${lu})"></td>`+
					`<td><button class="btn btn-xs" onclick="setSeg(${lu});"><i class="icons bth-icon" id="segc${lu}">&#xe390;</i></button></td>`+
				`</tr>`+
				`<tr id="mkSYH" class="${isM?"":"hide"}"><td>Start Y</td><td>${cfg.comp.seglen?'Height':'Stop Y'}</td></tr>`+
				`<tr id="mkSYD" class="${isM?"":"hide"}">`+
					`<td><input class="segn" id="seg${lu}sY" type="number" min="0" max="${mh-1}" value="0" oninput="updateLen(${lu})" onkeydown="segEnter(${lu})"></td>`+
					`<td><input class="segn" id="seg${lu}eY" type="number" min="0" max="${mh}" value="${isM?mh:1}" oninput="updateLen(${lu})" onkeydown="segEnter(${lu})"></td>`+
				`</tr>`+
			`</table>`+
			`<div class="h" id="seg${lu}len">${ledCount - ns} LEDs</div>`+
			`<div class="c"><button class="btn btn-p" onclick="resetUtil()">Cancel</button></div>`+
		`</div>`+
	`</div>`;
	gId('segutil').innerHTML = cn;
}

function resetUtil(off=false)
{
	gId('segutil').innerHTML = `<div class="seg btn btn-s${off?' off':''}" style="padding:0;margin-bottom:12px;">`
	+ '<label class="check schkl"><input type="checkbox" id="selall" onchange="selSegAll(this)"><span class="checkmark" title="Select all"></span></label>'
	+ `<div class="segname" ${off?'':'onclick="makeSeg()"'}><i class="icons btn-icon">&#xe18a;</i>Add segment</div>`
	+ '<div class="pop hide" onclick="event.stopPropagation();">'
	+ `<i class="icons g-icon" title="Select group" onclick="this.nextElementSibling.classList.toggle('hide');">&#xE34B;</i>`
	+ '<div class="pop-c hide"><span style="color:var(--c-f);" onclick="selGrp(0);">&#x278A;</span><span style="color:var(--c-r);" onclick="selGrp(1);">&#x278B;</span><span style="color:var(--c-g);" onclick="selGrp(2);">&#x278C;</span><span style="color:var(--c-l);" onclick="selGrp(3);">&#x278D;</span></div>'
	+ '</div></div>';
	gId('selall').checked = true;
	for (var i = 0; i <= lSeg; i++) {
		if (!gId(`seg${i}`)) continue;
		if (!gId(`seg${i}sel`).checked) gId('selall').checked = false; // uncheck if at least one is unselected.
	}
	if (lSeg>2) d.querySelectorAll("#Segments .pop").forEach((e)=>{e.classList.remove("hide");});
}

function makePlSel(p, el)
{
	var plSelContent = "";
	delete pJson["0"];	// remove filler preset
	Object.entries(pJson).sort(cmpP).forEach((a)=>{
		var n = a[1].n ? esc(a[1].n) : "Preset " + a[0];
		if (isPlaylist(a[1])) n += ' &#9654;'; // mark playlist
		if (cfg.comp.idsort) n = a[0] + ' ' + n;
		// skip endless playlists and itself
		if (!isPlaylist(a[1]) || (a[1].playlist.repeat > 0 && a[0]!=p)) plSelContent += `<option value="${a[0]}" ${a[0]==el?"selected":""}>${n}</option>`;
	});
	return plSelContent;
}

function refreshPlE(p)
{
	var plEDiv = gId(`ple${p}`);
	if (!plEDiv) return;
	var content = "<div class=\"first c\">Playlist entries</div>";
	plJson[p].ps.forEach((e,i)=>{content += makePlEntry(p,i);});

	content += `<div class="hrz"></div>`;
	plEDiv.innerHTML = content;
	var dels = plEDiv.getElementsByClassName("btn-pl-del");
	if (dels.length < 2) dels[0].style.display = "none";

	d.querySelectorAll(`#seg${p+100} .sel`).forEach((i)=>{
		if (i.dataset.val) {
			if (parseInt(i.dataset.val) > 0) i.value = i.dataset.val;
			else plJson[p].ps[i.dataset.index] = parseInt(i.value);
		}
	});
}

// p: preset ID, i: playlist item index
function addPl(p,i)
{
	const pl = plJson[p];
	pl.ps.splice(i+1,0,1);
	pl.dur.splice(i+1,0,pl.dur[i]);
	pl.transition.splice(i+1,0,pl.transition[i]);
	refreshPlE(p);
}

function delPl(p,i)
{
	const pl = plJson[p];
	if (pl.ps.length < 2) return;
	pl.ps.splice(i,1);
	pl.dur.splice(i,1);
	pl.transition.splice(i,1);
	refreshPlE(p);
}

function plePs(p,i,field)
{
	plJson[p].ps[i] = parseInt(field.value);
}

function pleDur(p,i,field)
{
	if (field.validity.valid)
		plJson[p].dur[i] = Math.floor(field.value*10);
}

function pleTr(p,i,field)
{
	const du = gId(`pl${p}du${i}`);
	const dv = parseFloat(du.value); // duaration value in seconds
	const max = parseFloat(field.max);
	let val = parseFloat(field.value);
	if (isNaN(val)) return;
	val = Math.min(val, max, dv > 0 ? dv : max); // limit to max or duration, whichever is smaller
	field.value = val;
	if (field.validity.valid)
		plJson[p].transition[i] = Math.floor(field.value*10);
}

function plR(p)
{
	var pl = plJson[p];
	pl.r = gId(`pl${p}rtgl`).checked;
	if (gId(`pl${p}rptgl`).checked) { // infinite
		pl.repeat = 0;
		delete pl.end;
		gId(`pl${p}o1`).style.display = "none";
	} else {
		pl.repeat = parseInt(gId(`pl${p}rp`).value);
		pl.end = parseInt(gId(`pl${p}selEnd`).value);
		gId(`pl${p}o1`).style.display = "block";
	}
}

function plM(p)
{
	const man = gId(`pl${p}manual`).checked;
	plJson[p].dur.forEach((e,i)=>{
		const d = gId(`pl${p}du${i}`);
		plJson[p].dur[i] = e = man ? 0 : 100;
		d.value = e/10; // 10s default 
		d.readOnly = man;
	});
}

function makeP(i,pl)
{
	var content = "";
	const bps = lastinfo.leds.bootps;
	if (pl) {
		if (i===0) plJson[0] = {
			ps: [1],
			dur: [100],
			transition: [tr],
			repeat: 0,
			r: false,
			end: 0
		};
		const rep = plJson[i].repeat ? plJson[i].repeat : 0;
		const man = plJson[i].dur == 0;
		content =
`<div id="ple${i}" style="margin-top:10px;"></div><label class="check revchkl">Shuffle
	<input type="checkbox" id="pl${i}rtgl" onchange="plR(${i})" ${plJson[i].r||rep<0?"checked":""}>
	<span class="checkmark"></span>
</label>
<label class="check revchkl">Manual advance
	<input type="checkbox" id="pl${i}manual" onchange="plM(${i})" ${man?"checked":""}>
	<span class="checkmark"></span>
</label>
<label class="check revchkl">Repeat indefinitely
	<input type="checkbox" id="pl${i}rptgl" onchange="plR(${i})" ${rep>0?"":"checked"}>
	<span class="checkmark"></span>
</label>
<div id="pl${i}o1" style="display:${rep>0?"block":"none"}">
<div class="c">Repeat <input type="number" id="pl${i}rp" oninput="plR(${i})" max=127 min=0 value=${rep>0?rep:1}> times</div>
<div class="sel">End preset:<br>
<div class="sel-p"><select class="sel-ple" id="pl${i}selEnd" onchange="plR(${i})" data-val=${plJson[i].end?plJson[i].end:0}>
<option value="0">None</option>
<option value="255" ${plJson[i].end && plJson[i].end==255?"selected":""}>Restore preset</option>
${makePlSel(i, plJson[i].end?plJson[i].end:0)}
</select></div></div>
</div>
<div class="c"><button class="btn btn-p" onclick="testPl(${i}, this)"><i class='icons btn-icon'>&#xe139;</i>Test</button></div>`;
	} else {
		content =
`<label class="check revchkl">
	<span class="lstIname">Include brightness</span>
	<input type="checkbox" id="p${i}ibtgl" checked>
	<span class="checkmark"></span>
</label>
<label class="check revchkl">
	<span class="lstIname">Save segment bounds</span>
	<input type="checkbox" id="p${i}sbtgl" checked>
	<span class="checkmark"></span>
</label>
<label class="check revchkl">
	<span class="lstIname">Checked segments only</span>
	<input type="checkbox" id="p${i}sbchk">
	<span class="checkmark"></span>
</label>`;
		if (Array.isArray(lastinfo.maps) && lastinfo.maps.length>1) {
			content += `<div class="lbl-l">Ledmap:&nbsp;<div class="sel-p"><select class="sel-p" id="p${i}lmp"><option value="">Unchanged</option>`;
			for (const k of lastinfo.maps) content += `<option value="${k.id}"${(i>0 && pJson[i].ledmap==k.id)?" selected":""}>${k.id==0?'Default':(k.n?esc(k.n):'ledmap'+k.id+'.json')}</option>`;
			content += "</select></div></div>";
		}
	}

	return `<input type="text" class="ptxt ${i==0?'show':''}" id="p${i}txt" autocomplete="off" maxlength=32 value="${(i>0)?pName(i):""}" placeholder="Enter name..."/>
<div class="c">Quick load label: <input type="text" class="stxt" maxlength=2 value="${qlName(i)}" id="p${i}ql" autocomplete="off"/></div>
<div class="h">(leave empty for no Quick load button)</div>
<div ${pl&&i==0?"style='display:none'":""}>
<label class="check revchkl">
	<span class="lstIname">${pl?"Show playlist editor":(i>0)?"Overwrite with state":"Use current state"}</span>
	<input type="checkbox" id="p${i}cstgl" onchange="tglCs(${i})" ${(i==0||pl)?"checked":""}>
	<span class="checkmark"></span>
</label>
</div>
<div class="po2" id="p${i}o2">API command<br><textarea class="apitxt" id="p${i}api"></textarea></div>
<div class="po1" id="p${i}o1">${content}</div>
<label class="check revchkl">
	<span class="lstIname">Apply at boot</span>
	<input type="checkbox" id="p${i}bps" ${i>0&&i==bps?"checked":""}>
	<span class="checkmark"></span>
</label>
<div class="c m6">Save to ID <input id="p${i}id" type="number" oninput="checkUsed(${i})" max=250 min=1 value=${(i>0)?i:getLowestUnusedP()}></div>
<div class="c">
	<button class="btn btn-p" onclick="saveP(${i},${pl})"><i class="icons btn-icon">&#xe390;</i>Save</button>
	${(i>0)?'<button class="btn btn-p" id="p'+i+'del" onclick="delP('+i+')"><i class="icons btn-icon">&#xe037;</i>Delete':'<button class="btn btn-p" onclick="resetPUtil()">Cancel'}</button>
</div>
<div class="pwarn ${(i>0)?"bp":""} c" id="p${i}warn"></div>
${(i>0)? ('<div class="h">ID ' +i+ '</div>'):""}`;
}

function makePUtil()
{
	let p = gId('putil');
	p.classList.remove('staybot');
	p.classList.add('pres');
	p.innerHTML = `<div class="presin expanded">${makeP(0)}</div>`;
	let pTx = gId('p0txt');
	pTx.focus();
	pTx.value = eJson.find((o)=>{return o.id==selectedFx}).name;
	pTx.select();
	p.scrollIntoView({
		behavior: 'smooth',
		block: 'center'
	});
	gId('psFind').classList.remove('staytop');
}

function makePlEntry(p,i)
{
	const man = gId(`pl${p}manual`).checked;
	return `<div class="plentry">
	<div class="hrz"></div>
	<table>
	<tr>
		<td width="80%" colspan=2>
			<div class="sel-p"><select class="sel-pl" onchange="plePs(${p},${i},this)" data-val="${plJson[p].ps[i]}" data-index="${i}">
			${makePlSel(p, plJson[p].ps[i])}
			</select></div>
		</td>
		<td class="c"><button class="btn btn-pl-add" onclick="addPl(${p},${i})"><i class="icons btn-icon">&#xe18a;</i></button></td>
	</tr>
	<tr>
		<td class="c">Duration <i style="font-size:70%;">(0=inf.)</i></td>
		<td class="c">Transition</td>
		<td class="c">#${i+1}</td>
	</tr>
	<tr>
		<td class="c" width="40%"><input class="segn" type="number" style="width:7ch" placeholder="Duration" max=4294967 min=0.0 step=0.1 oninput="pleDur(${p},${i},this)" value="${plJson[p].dur[i]/10.0}" id="pl${p}du${i}" ${man?"readonly":""}>s</td>
		<td class="c" width="40%"><input class="segn" type="number" style="width:4ch" placeholder="Transition" max=65.5 min=0.0 step=0.1 oninput="pleTr(${p},${i},this)" onfocus="pleTr(${p},${i},this)" value="${plJson[p].transition[i]/10.0}" id="pl${p}tr${i}">s</td>
		<td class="c"><button class="btn btn-pl-del" onclick="delPl(${p},${i})"><i class="icons btn-icon">&#xe037;</i></button></div></td>
	</tr>
	</table>
</div>`;
}

function makePlUtil()
{
	if (pNum < 2) {
		showToast("You need at least 2 presets to make a playlist!"); //return;
	}
	let p = gId('putil');
	p.classList.remove('staybot');
	p.classList.add('pres');
	p.innerHTML = `<div class="presin expanded" id="seg100">${makeP(0,true)}</div></div>`;
	refreshPlE(0);
	gId('p0txt').focus();
	p.scrollIntoView({
		behavior: 'smooth',
		block: 'center'
	});
	gId('psFind').classList.remove('staytop');
}

function resetPUtil()
{
	gId('psFind').classList.add('staytop');
	let p = gId('putil');
	p.classList.add('staybot');
	p.classList.remove('pres');
	p.innerHTML = `<button class="btn btn-s" onclick="makePUtil()" style="float:left;"><i class="icons btn-icon">&#xe18a;</i>Preset</button>`
	+ `<button class="btn btn-s" onclick="makePlUtil()" style="float:right;"><i class="icons btn-icon">&#xe18a;</i>Playlist</button>`;
}

function tglCs(i)
{
	var pss = gId(`p${i}cstgl`).checked;
	gId(`p${i}o1`).style.display = pss? "block" : "none";
	gId(`p${i}o2`).style.display = !pss? "block" : "none";
}

function tglSegn(s)
{
	let t = gId(s<100?`seg${s}t`:`p${s-100}txt`);
	if (t) {
		t.classList.toggle('show');
		t.focus();
		t.select();
	}
	event.preventDefault();
	event.stopPropagation();
}

function selSegAll(o)
{
	var obj = {"seg":[]};
	for (let i=0; i<=lSeg; i++) if (gId(`seg${i}`)) obj.seg.push({"id":i,"sel":o.checked});
	requestJson(obj);
}

function selSegEx(s)
{
	var obj = {"seg":[]};
	for (let i=0; i<=lSeg; i++) if (gId(`seg${i}`)) obj.seg.push({"id":i,"sel":(i==s)});
	obj.mainseg = s;
	requestJson(obj);
}

function selSeg(s)
{
	var sel = gId(`seg${s}sel`).checked;
	var obj = {"seg": {"id": s, "sel": sel}};
	requestJson(obj);
}

function selGrp(g)
{
	event.preventDefault();
	event.stopPropagation();
	var obj = {"seg":[]};
	for (let i=0; i<=lSeg; i++) if (gId(`seg${i}`)) obj.seg.push({"id":i,"sel":false});
	gId(`segcont`).querySelectorAll(`div[data-set="${g}"]`).forEach((s)=>{
		let i = parseInt(s.id.substring(3));
		obj.seg[i] = {"id":i,"sel":true};
	});
	if (obj.seg.length) requestJson(obj);
}

function rptSeg(s)
{
	//TODO: 2D support
	var name = gId(`seg${s}t`).value;
	var start = parseInt(gId(`seg${s}s`).value);
	var stop = parseInt(gId(`seg${s}e`).value);
	if (stop == 0) {return;}
	var rev = gId(`seg${s}rev`).checked;
	var mi = gId(`seg${s}mi`).checked;
	var sel = gId(`seg${s}sel`).checked;
	var pwr = gId(`seg${s}pwr`).classList.contains('act');
	var obj = {"seg": {"id": s, "n": name, "start": start, "stop": (cfg.comp.seglen?start:0)+stop, "rev": rev, "mi": mi, "on": pwr, "bri": parseInt(gId(`seg${s}bri`).value), "sel": sel}};
	if (gId(`seg${s}grp`)) {
		var grp = parseInt(gId(`seg${s}grp`).value);
		var spc = parseInt(gId(`seg${s}spc`).value);
		var ofs = parseInt(gId(`seg${s}of` ).value);
		obj.seg.grp = grp;
		obj.seg.spc = spc;
		obj.seg.of  = ofs;
	}
	obj.seg.rpt = true;
	expand(s);
	requestJson(obj);
}

function setSeg(s)
{
	var name = gId(`seg${s}t`).value;
	let sX = gId(`seg${s}s`);
	let eX = gId(`seg${s}e`);
	var start = parseInt(sX.value);
	var stop = parseInt(eX.value) + (cfg.comp.seglen?start:0);
	if (start<sX.min || start>sX.max) {sX.value=sX.min; return;} // prevent out of bounds
	if (stop<eX.min || stop-(cfg.comp.seglen?start:0)>eX.max) {eX.value=eX.max; return;} // prevent out of bounds
	if ((cfg.comp.seglen && stop == 0) || (!cfg.comp.seglen && stop <= start)) {delSeg(s); return;}
	var obj = {"seg": {"id": s, "n": name, "start": start, "stop": stop}};
	if (isM && start<mw*mh) {
		let sY = gId(`seg${s}sY`);
		let eY = gId(`seg${s}eY`);
		var startY = parseInt(sY.value);
		var stopY = parseInt(eY.value) + (cfg.comp.seglen?startY:0);
		if (startY<sY.min || startY>sY.max) {sY.value=sY.min; return;} // prevent out of bounds
		if (stopY<eY.min || stopY>eY.max) {eY.value=eY.max; return;} // prevent out of bounds
		obj.seg.startY = startY;
		obj.seg.stopY = stopY;
	}
	let g = gId(`seg${s}grp`);
	if (g) { // advanced options, not present in new segment dialog (makeSeg())
		let grp = parseInt(g.value);
		let spc = parseInt(gId(`seg${s}spc`).value);
		let ofs = parseInt(gId(`seg${s}of` ).value);
		obj.seg.grp = grp;
		obj.seg.spc = spc;
		obj.seg.of  = ofs;
		if (isM && gId(`seg${s}tp`)) obj.seg.tp = gId(`seg${s}tp`).checked;
	}
	resetUtil(); // close add segment dialog just in case
	requestJson(obj);
}

function delSeg(s)
{
	hideTooltip();
	if (segCount < 2) {
		showToast("You need to have multiple segments to delete one!");
		return;
	}
	segCount--;
	var obj = {"seg": {"id": s, "stop": 0}};
	requestJson(obj);
}

function setRev(s)
{
	var rev = gId(`seg${s}rev`).checked;
	var obj = {"seg": {"id": s, "rev": rev}};
	requestJson(obj);
}

function setRevY(s)
{
	var rev = gId(`seg${s}rY`).checked;
	var obj = {"seg": {"id": s, "rY": rev}};
	requestJson(obj);
}

function setMi(s)
{
	var mi = gId(`seg${s}mi`).checked;
	var obj = {"seg": {"id": s, "mi": mi}};
	requestJson(obj);
}

function setMiY(s)
{
	var mi = gId(`seg${s}mY`).checked;
	var obj = {"seg": {"id": s, "mY": mi}};
	requestJson(obj);
}

function setM12(s)
{
	var value = gId(`seg${s}m12`).selectedIndex;
	var obj = {"seg": {"id": s, "m12": value}};
	requestJson(obj);
}

function setSi(s)
{
	var value = gId(`seg${s}si`).selectedIndex;
	var obj = {"seg": {"id": s, "si": value}};
	requestJson(obj);
}

function setBm(s)
{
	var value = gId(`seg${s}bm`).value;
	var obj = {"seg": {"id": s, "bm": value}};
	requestJson(obj);
}

function setTp(s)
{
	var tp = gId(`seg${s}tp`).checked;
	var obj = {"seg": {"id": s, "tp": tp}};
	requestJson(obj);
}

function setGrp(s, g)
{
	event.preventDefault();
	event.stopPropagation();
	var obj = {"seg": {"id": s, "set": g}};
	requestJson(obj);
}

function setSegPwr(s)
{
	var pwr = gId(`seg${s}pwr`).classList.contains('act');
	var obj = {"seg": {"id": s, "on": !pwr}};
	requestJson(obj);
}

function setSegBri(s)
{
	var obj = {"seg": {"id": s, "bri": parseInt(gId(`seg${s}bri`).value)}};
	requestJson(obj);
}

function tglFreeze(s=null)
{
	var obj = {"seg": {"frz": "t"}}; // toggle
	if (s!==null) {
		obj.seg.id = s;
		// if live segment, enter live override (which also unfreezes)
		if (lastinfo && s==lastinfo.liveseg && lastinfo.live) obj = {"lor":1};
	}
	requestJson(obj);
}

function setFX(ind = null)
{
	if (ind === null) {
		ind = parseInt(d.querySelector('#fxlist input[name="fx"]:checked').value);
	} else {
		d.querySelector(`#fxlist input[name="fx"][value="${ind}"]`).checked = true;
	}

	// Close effect dialog in simplified UI
	if (simplifiedUI) {
		gId("fx").lastElementChild.close();
	}

	var obj = {"seg": {"fx": parseInt(ind), "fxdef": cfg.comp.fxdef}}; // fxdef sets effect parameters to default values
	requestJson(obj);
}

function setPalette(paletteId = null)
{
	if (paletteId === null) {
		paletteId = parseInt(d.querySelector('#pallist input[name="palette"]:checked').value);
	} else {
		d.querySelector(`#pallist input[name="palette"][value="${paletteId}"]`).checked = true;
	}

	// Close palette dialog in simplified UI
	if (simplifiedUI) {
		gId("palw").lastElementChild.close();
	}

	var obj = {"seg": {"pal": paletteId}};
	requestJson(obj);
}

function setBri()
{
	var obj = {"bri": parseInt(gId('sliderBri').value)};
	requestJson(obj);
}

function setSpeed()
{
	var obj = {"seg": {"sx": parseInt(gId('sliderSpeed').value)}};
	requestJson(obj);
}

function setIntensity()
{
	var obj = {"seg": {"ix": parseInt(gId('sliderIntensity').value)}};
	requestJson(obj);
}

function setCustom(i=1)
{
	if (i<1 || i>3) return;
	var obj = {"seg": {}};
	var val = parseInt(gId(`sliderC${i}`).value);
	if      (i===3) obj.seg.c3 = val;
	else if (i===2) obj.seg.c2 = val;
	else            obj.seg.c1 = val;
	requestJson(obj);
}

function setOption(i=1, v=false)
{
	if (i<1 || i>3) return;
	var obj = {"seg": {}};
	if      (i===3) obj.seg.o3 = !(!v); //make sure it is bool
	else if (i===2) obj.seg.o2 = !(!v); //make sure it is bool
	else            obj.seg.o1 = !(!v); //make sure it is bool
	requestJson(obj);
}

function setLor(i)
{
	var obj = {"lor": i};
	requestJson(obj);
}

function setPreset(i)
{
	var obj = {"ps":i};
	if (!isPlaylist(i) && pJson && pJson[i] && (!pJson[i].win || pJson[i].win.indexOf("Please") <= 0)) {
		// we will send the complete preset content as to avoid delay introduced by
		// async nature of applyPreset() and having to read the preset from file system.
		obj = {"pd":i}; // use "pd" instead of "ps" to indicate that we are sending the preset content directly
		Object.assign(obj, pJson[i]);
		delete obj.ql; // no need for quick load
		delete obj.n;  // no need for name
	}
	if (isPlaylist(i)) obj.on = true; // force on
	showToast("Loading preset " + pName(i) +" (" + i + ")");
	requestJson(obj);
}

function saveP(i,pl)
{
	pI = parseInt(gId(`p${i}id`).value);
	if (!pI || pI < 1) pI = (i>0) ? i : getLowestUnusedP();
	if (pI > 250) {alert("Preset ID must be 250 or less."); return;}
	pN = gId(`p${i}txt`).value;
	if (pN == "") pN = (pl?"Playlist ":"Preset ") + pI;
	var obj = {};
	if (!gId(`p${i}cstgl`).checked) {
		var raw = gId(`p${i}api`).value;
		try {
			obj = JSON.parse(raw);
		} catch (e) {
			obj.win = raw;
			if (raw.length < 2) {
				gId(`p${i}warn`).innerHTML = "&#9888; Please enter your API command first";
				return;
			} else if (raw.indexOf('{') > -1) {
				gId(`p${i}warn`).innerHTML = "&#9888; Syntax error in custom JSON API command";
				return;
			} else if (raw.indexOf("Please") == 0) {
				gId(`p${i}warn`).innerHTML = "&#9888; Please refresh the page before modifying this preset";
				return;
			}
		}
		obj.o = true;
	} else {
		if (pl) {
			plJson[i].ps.forEach((_,idx) => {
				const trField = gId(`pl${i}tr${idx}`);
				if (trField) pleTr(i, idx, trField); // make sure transition time is not longer than duration
			});
			obj.playlist = plJson[i];
			obj.on = true;
			obj.o = true;
		} else {
			obj.ib = gId(`p${i}ibtgl`).checked;
			obj.sb = gId(`p${i}sbtgl`).checked;
			obj.sc = gId(`p${i}sbchk`).checked;
			if (gId(`p${i}lmp`) && gId(`p${i}lmp`).value!=="") obj.ledmap = parseInt(gId(`p${i}lmp`).value);
		}
	}
	const bpc = gId(`p${i}bps`);
	if (bpc.checked) obj.bootps = pI;
	else if (pI == lastinfo.leds.bootps) obj.bootps = 0; // saving to the current boot preset's ID with the box unticked: clear boot preset
	obj.psave = pI;
	obj.n = pN;
	var pQN = gId(`p${i}ql`).value;
	if (pQN.length > 0) obj.ql = pQN;

	showToast("Saving " + esc(pN) +" (" + pI + ")");
	requestJson(obj);
	if (obj.o) {
		pJson[pI] = Object.assign({}, obj); // copy, requestJson() still needs the unmodified object for retries
		delete pJson[pI].psave;
		delete pJson[pI].bootps;
		delete pJson[pI].o;
		delete pJson[pI].v;
		delete pJson[pI].time;
	} else {
		pJson[pI] = {"n":pN, "win":"Please refresh the page to see this newly saved command."};
		if (obj.win) pJson[pI].win = obj.win;
		if (obj.ql)  pJson[pI].ql = obj.ql;
	}
	populatePresets();
	resetPUtil();
	setTimeout(()=>{loadPresets();}, 750); // force reloading of presets
}

function testPl(i,bt) {
	if (bt.dataset.test == 1) {
		bt.dataset.test = 0;
		bt.innerHTML = "<i class='icons btn-icon'>&#xe139;</i>Test";
		stopPl();
		return;
	}
	bt.dataset.test = 1;
	bt.innerHTML = "<i class='icons btn-icon'>&#xe38f;</i>Stop";
	var obj = {};
	obj.playlist = plJson[i];
	obj.on = true;
	requestJson(obj);
}

function stopPl() {
	requestJson({playlist:{}})
}

function delP(i) {
	var bt = gId(`p${i}del`);
	if (bt.dataset.cnf == 1) {
		var obj = {"pdel": i};
		requestJson(obj);
		delete pJson[i];
		populatePresets();
		gId('putil').classList.add('staybot');
	} else {
		bt.style.color = "var(--c-r)";
		bt.innerHTML = "<i class='icons btn-icon'>&#xe037;</i>Delete!";
		bt.dataset.cnf = 1;
	}
}

function selectSlot(b)
{
	csel = b;
	var cd = gId('csl').children;
	for (let i of cd) i.classList.remove('sl');
	cd[b].classList.add('sl');
	setPicker(rgbStr(cd[b].dataset));
	// force slider update on initial load (picker "color:change" not fired if black)
	if (cpick.color.value == 0) updatePSliders();
	gId('sliderW').value = parseInt(cd[b].dataset.w);
	updateTrail(gId('sliderW'));
	redrawPalPrev();
}

// set the color from a hex string. Used by quick color selectors
var lasth = 0;
function pC(col)
{
	if (col == "rnd") {
		col = {h: 0, s: 0, v: 100};
		col.s = Math.floor((Math.random() * 50) + 50);
		do {
			col.h = Math.floor(Math.random() * 360);
		} while (Math.abs(col.h - lasth) < 50);
		lasth = col.h;
	}
	setPicker(col);
	setColor(0);
}

function updatePSliders() {
	// update RGB sliders
	var col = cpick.color.rgb;
	gId('sliderR').value = col.r;
	gId('sliderG').value = col.g;
	gId('sliderB').value = col.b;

	// update hex field
	var str = cpick.color.hexString.substring(1);
	var w = parseInt(gId("csl").children[csel].dataset.w);
	if (w > 0) str += w.toString(16);
	gId('hexc').value = str;
	gId('hexcnf').style.backgroundColor = "var(--c-3)";

	// update HSV sliders
	var c;
	let h = cpick.color.hue;
	let s = cpick.color.saturation;
	let v = cpick.color.value;

	gId("sliderH").value = h;
	gId("sliderS").value = s;
	gId('sliderV').value = v;

	c = iro.Color.hsvToRgb({"h":h,"s":100,"v":100});
	gId("sliderS").nextElementSibling.style.backgroundImage = 'linear-gradient(90deg, #aaa -15%, rgb('+c.r+','+c.g+','+c.b+'))';

	c = iro.Color.hsvToRgb({"h":h,"s":s,"v":100});
	gId('sliderV').nextElementSibling.style.backgroundImage = 'linear-gradient(90deg, #000 -15%, rgb('+c.r+','+c.g+','+c.b+'))';

	// update Kelvin slider
	gId('sliderK').value = cpick.color.kelvin;
}

function hexEnter()
{
	if(event.keyCode == 13) fromHex();
}

function segEnter(s) {
	if(event.keyCode == 13) setSeg(s);
}

function fromHex()
{
	var str = gId('hexc').value;
	let w = parseInt(str.substring(6), 16);
	try {
		setPicker("#" + str.substring(0,6));
	} catch (e) {
		setPicker("#ffaa00");
	}
	gId("csl").children[csel].dataset.w = isNaN(w) ? 0 : w;
	setColor(2);
}

function setPicker(rgb) {
	var c = new iro.Color(rgb);
	if (c.value > 0) cpick.color.set(c);
	else cpick.color.setChannel('hsv', 'v', 0);
	updateTrail(gId('sliderR'));
	updateTrail(gId('sliderG'));
	updateTrail(gId('sliderB'));
}

function fromH()
{
	cpick.color.setChannel('hsv', 'h', gId('sliderH').value);
}

function fromS()
{
	cpick.color.setChannel('hsv', 's', gId('sliderS').value);
}

function fromV()
{
	cpick.color.setChannel('hsv', 'v', gId('sliderV').value);
}

function fromK()
{
	cpick.color.set({ kelvin: gId('sliderK').value });
}

function fromRgb()
{
	var r = gId('sliderR').value;
	var g = gId('sliderG').value;
	var b = gId('sliderB').value;
	setPicker(`rgb(${r},${g},${b})`);
	let cd = gId('csl').children[csel]; // color slots
	cd.dataset.r = r;
	cd.dataset.g = g;
	cd.dataset.b = b;
	setCSL(cd);
}

function fromW()
{
	let w = gId('sliderW');
	let cd = gId('csl').children[csel]; // color slots
	cd.dataset.w = w.value;
	setCSL(cd);
	updateTrail(w);
}

// sr 0: from RGB sliders, 1: from picker, 2: from hex
function setColor(sr)
{
	var cd = gId('csl').children[csel]; // color slots
	let cdd = cd.dataset;
	let w = parseInt(cdd.w), r = parseInt(cdd.r), g = parseInt(cdd.g), b = parseInt(cdd.b);
	if (sr == 1 && isRgbBlack(cdd)) cpick.color.setChannel('hsv', 'v', 100);
	if (sr != 2 && hasWhite) w = parseInt(gId('sliderW').value);
	var col = cpick.color.rgb;
	cdd.r = r = hasRGB ? col.r : w;
	cdd.g = g = hasRGB ? col.g : w;
	cdd.b = b = hasRGB ? col.b : w;
	cdd.w = w;
	setCSL(cd);
	var obj = {"seg": {"col": [[],[],[]]}};
	obj.seg.col[csel] = [r, g, b, w];
	requestJson(obj);
}

function setBalance(b)
{
	var obj = {"seg": {"cct": parseInt(b)}};
	requestJson(obj);
}

function rmtTgl(ip,i) {
	event.preventDefault();
	event.stopPropagation();
	fetch(`http://${ip}/win&T=2`, {
		method: 'get'
	})
	.then((r)=>{
		return r.text();
	})
	.then((t)=>{
		let c = (new window.DOMParser()).parseFromString(t, "text/xml");
		// perhaps just i.classList.toggle("off"); would be enough
		if (c.getElementsByTagName('ac')[0].textContent === "0") {
			i.classList.add("off");
		} else {
			i.classList.remove("off");
		}
	});
}

var hc = 0;
setInterval(()=>{
	if (!isInfo) return;
	hc+=18;
	if (hc>300) hc=0;
	if (hc>200)hc=306;
	if (hc==144) hc+=36;
	if (hc==108) hc+=18;
	gId('heart').style.color = `hsl(${hc}, 100%, 50%)`;
}, 910);

function openGH() { window.open("https://github.com/wled/WLED/wiki"); }

var cnfr = false;
function cnfReset()
{
	if (!cnfr) {
		var bt = gId('resetbtn');
		bt.style.color = "var(--c-r)";
		bt.innerHTML = "Confirm Reboot";
		cnfr = true; return;
	}
	window.location.href = getURL("/reset");
}

var cnfrS = false;
function rSegs()
{
	var bt = gId('rsbtn');
	if (!cnfrS) {
		bt.style.color = "var(--c-r)";
		bt.innerHTML = "Confirm reset";
		cnfrS = true; return;
	}
	cnfrS = false;
	bt.style.color = "var(--c-f)";
	bt.innerHTML = "Reset segments";
	requestJson({"rSeg": true}); // send reset segment request, calls makeAutoSegments() in firmware
}

function loadPalettesData() {
	return new Promise((resolve) => {
		if (palettesData) return resolve(); // already loaded
		var lsPalData = localStorage.getItem("wledPalx");
		if (lsPalData) {
			try {
				var d = JSON.parse(lsPalData);
				if (d && d.vid == lastinfo.vid && d.pcount == lastinfo.palcount) {
					palettesData = d.p;
					redrawPalPrev();
					return resolve();
				}
			} catch (e) {}
		}

		palettesData = {};
		getPalettesData(0, () => {
			localStorage.setItem("wledPalx", JSON.stringify({
				p: palettesData,
				vid: lastinfo.vid,
				pcount: lastinfo.palcount // total palette count, refresh cache if it changes
			}));
			redrawPalPrev();
			setTimeout(resolve, 99); // delay optional
		});
	});
}

function getPalettesData(page, callback, retry=0) {
	fetch(getURL(`/json/palx?page=${page}`), {method: 'get'})
	.then(res => res.ok ? res.json() : Promise.reject())
	.then(json => {
		palettesData = Object.assign({}, palettesData, json.p);
		if (page < json.m) setTimeout(()=>{ getPalettesData(page + 1, callback); }, 75);
		else callback();
	})
	.catch((error)=>{
		if (retry<5) {
			setTimeout(()=>{getPalettesData(page,callback,retry+1);}, 100);
		} else {
			showToast(error, true);
			callback();
		}
	});
}

/*
function hideModes(txt)
{
	for (let e of (gId('fxlist').querySelectorAll('.lstI')||[])) {
		let iT = e.querySelector('.lstIname').innerText;
		let f = false;
		if (txt==="2D") f = iT.indexOf("\u25A6") >= 0 && iT.indexOf("\u22EE") < 0; // 2D && !1D
		else f = iT.indexOf(txt) >= 0;
		if (f) e.classList.add('hide'); //else e.classList.remove('hide');
	}
}
*/
function search(field, listId = null) {
	field.nextElementSibling.style.display = (field.value !== '') ? 'block' : 'none';
	if (!listId) return;

	const search = field.value !== '';

	// restore default preset sorting if no search term is entered
	if (!search) {
		if (listId === 'pcont') { populatePresets(); return; }
		if (listId === 'pallist') {
			let id = parseInt(d.querySelector('#pallist input[name="palette"]:checked').value); // preserve selected palette
			populatePalettes();
			updateSelectedPalette(id);
			return;
		}
	}

	// clear filter if searching in fxlist
	if (listId === 'fxlist' && search) {
		gId("filters").querySelectorAll("input[type=checkbox]").forEach((e) => { e.checked = false; });
	}

	// do not search if filter is active
	if (gId("filters").querySelectorAll("input[type=checkbox]:checked").length) return;

	// filter list items but leave (Default & Solid) always visible
	const listItems = gId(listId).querySelectorAll('.lstI');
	listItems.forEach((listItem, i) => {
		if (listId !== 'pcont' && i === 0) return;
		const listItemName = listItem.querySelector('.lstIname').innerText.toUpperCase();
		const searchIndex = listItemName.indexOf(field.value.toUpperCase());
		if (searchIndex < 0) {
			listItem.dataset.searchIndex = Number.MAX_SAFE_INTEGER;
		} else {
			listItem.dataset.searchIndex = searchIndex;
		}
		listItem.style.display = (searchIndex < 0) && !listItem.classList.contains("selected") ? 'none' : '';
	});

	// sort list items by search index and name
	const sortedListItems = Array.from(listItems).sort((a, b) => {
		const aSearchIndex = parseInt(a.dataset.searchIndex);
		const bSearchIndex = parseInt(b.dataset.searchIndex);

		if (aSearchIndex !== bSearchIndex) {
			return aSearchIndex - bSearchIndex;
		}

		const aName = a.querySelector('.lstIname').innerText.toUpperCase();
		const bName = b.querySelector('.lstIname').innerText.toUpperCase();

		return aName.localeCompare(bName);
	});
	sortedListItems.forEach(item => {
		gId(listId).append(item);
	});

	// scroll to first search result
	const firstVisibleItem = sortedListItems.find(item => item.style.display !== 'none' && !item.classList.contains('sticky') && !item.classList.contains('selected'));
	if (firstVisibleItem && search) {
		firstVisibleItem.scrollIntoView({ behavior: "instant", block: "center" });
	}
}

function clean(clearButton) {
	clearButton.style.display = 'none';
	const inputField = clearButton.previousElementSibling;
	inputField.value = '';
	search(inputField, clearButton.parentElement.nextElementSibling.id);
}

function initFilters() {
	gId("filters").querySelectorAll("input[type=checkbox]").forEach((e) => { e.checked = false; });
}

function filterFocus(e) {
	const f = gId("filters");
	const c = !!f.querySelectorAll("input[type=checkbox]:checked").length;
	const h = f.offsetHeight;
	const sti = parseInt(getComputedStyle(d.documentElement).getPropertyValue('--sti'));
	if (e.type === "focus") {
		// compute sticky top (with delay for transition)
		if (!h) setTimeout(() => {
			sCol('--sti', (sti+f.offsetHeight) + "px"); // has an unpleasant consequence on palette offset
		}, 255);
		f.classList.remove('fade');	// immediately show (still has transition)
	}
	if (e.type === "blur") {
		setTimeout(() => {
			if (e.target === d.activeElement && d.hasFocus()) return;
			// do not hide if filter is active
			if (!c) {
				// compute sticky top
				sCol('--sti', (sti-h) + "px"); // has an unpleasant consequence on palette offset
				f.classList.add('fade');
			}
		}, 255);	// wait with hiding
	}
}

function filterFx() {
	const inputField = gId('fxFind').children[0];
	inputField.value = '';
	inputField.focus();
	clean(inputField.nextElementSibling);
	gId("fxlist").querySelectorAll('.lstI').forEach((listItem, i) => {
		const listItemName = listItem.querySelector('.lstIname').innerText;
		let hide = false;
		gId("filters").querySelectorAll("input[type=checkbox]").forEach((e) => { if (e.checked && !listItemName.includes(e.dataset.flt)) hide = i > 0 /*true*/; });
		listItem.style.display = hide && !listItem.classList.contains("selected") ? 'none' : '';
	});
}

function preventBlur(e) {
	if (e.target === gId("fxFind").children[0] || e.target === gId("filters")) return;
	e.preventDefault();
}

// make sure "dur" and "transition" are arrays with at least the length of "ps"
function formatArr(pl) {
	var l = pl.ps.length;
	if (!Array.isArray(pl.dur)) {
		var v = pl.dur;
		if (isNaN(v)) v = 100;
		pl.dur = [v];
	}
	var l2 = pl.dur.length;
	if (l2 < l)
	{
		for (var i = 0; i < l - l2; i++)
			pl.dur.push(pl.dur[l2-1]);
	}

	if (!Array.isArray(pl.transition)) {
		var v = pl.transition;
		if (isNaN(v)) v = tr;
		pl.transition = [v];
	}
	var l2 = pl.transition.length;
	if (l2 < l)
	{
		for (var i = 0; i < l - l2; i++)
			pl.transition.push(pl.transition[l2-1]);
	}
}

function expand(i)
{
	var seg = i<100 ? gId('seg' +i) : gId(`p${i-100}o`);
	let ps = gId("pcont").children; // preset wrapper
	if (i>100) for (let p of ps) { p.classList.remove('selected'); if (p!==seg) p.classList.remove('expanded'); } // collapse all other presets & remove selected

	seg.classList.toggle('expanded');

	// presets
	if (i >= 100) {
		var p = i-100;
		if (seg.classList.contains('expanded')) {
			if (isPlaylist(p)) {
				plJson[p] = pJson[p].playlist;
				// make sure all keys are present in plJson[p]
				formatArr(plJson[p]);
				if (isNaN(plJson[p].repeat)) plJson[p].repeat = 0;
				if (!plJson[p].r) plJson[p].r = false;
				if (isNaN(plJson[p].end)) plJson[p].end = 0;
				gId('seg' +i).innerHTML = makeP(p,true);
				refreshPlE(p);
			} else {
				gId('seg' +i).innerHTML = makeP(p);
			}
			var papi = papiVal(p);
			gId(`p${p}api`).value = papi;
			if (papi.indexOf("Please") == 0) gId(`p${p}cstgl`).checked = false;
			tglCs(p);
			gId('putil').classList.remove('staybot');
		} else {
			updatePA();
			gId('seg' +i).innerHTML = "";
			gId('putil').classList.add('staybot');
		}
	}

	seg.scrollIntoView({
		behavior: 'smooth',
		block: 'center'
	});
}

function unfocusSliders()
{
	gId("sliderBri").blur();
	gId("sliderSpeed").blur();
	gId("sliderIntensity").blur();
}

// sliding UI
const _C = d.querySelector('.container'), N = 4;

let iSlide = 0, x0 = null, scrollS = 0, locked = false;

function unify(e) {	return e.changedTouches ? e.changedTouches[0] : e; }

function hasIroClass(classList)
{
	let found = false;
	classList.forEach((e)=>{ if (e.startsWith('Iro')) found = true; });
	return found;
}
//required by rangetouch.js
function lock(e)
{
	if (pcMode || simplifiedUI) return;
	var l = e.target.classList;
	var pl = e.target.parentElement.classList;

	if (l.contains('noslide') || hasIroClass(l) || hasIroClass(pl)) return;

	x0 = unify(e).clientX;
	scrollS = gEBCN("tabcontent")[iSlide].scrollTop;

	_C.classList.toggle('smooth', !(locked = true));
}
//required by rangetouch.js
function move(e)
{
	if(!locked || pcMode || simplifiedUI) return;
	var clientX = unify(e).clientX;
	var dx = clientX - x0;
	var s = Math.sign(dx);
	var f = +(s*dx/wW).toFixed(2);

	if((clientX != 0) &&
		(iSlide > 0 || s < 0) && (iSlide < N - 1 || s > 0) &&
		f > 0.12 &&
		gEBCN("tabcontent")[iSlide].scrollTop == scrollS)
	{
		_C.style.setProperty('--i', iSlide -= s);
		f = 1 - f;
		updateTablinks(iSlide);
	}
	_C.style.setProperty('--f', f);
	_C.classList.toggle('smooth', !(locked = false));
	x0 = null;
}

function size()
{
	wW = window.innerWidth;
	var h = gId('top').clientHeight;
	sCol('--th', h + "px");
	sCol('--bh', gId('bot').clientHeight + "px");
	if (isLv) h -= 4;
	sCol('--tp', h + "px");
	togglePcMode();
	lastw = wW;
}

function togglePcMode(fromB = false)
{
	let ap = (fromB && !lastinfo) || (lastinfo && lastinfo.wifi && lastinfo.wifi.ap);
	if (fromB) {
		pcModeA = !pcModeA;
		localStorage.setItem('pcm', pcModeA);
	}
	pcMode = (wW >= 1024) && pcModeA;
	if (cpick) cpick.resize(pcMode && wW>1023 && wW<1250 ? 230 : 260); // for tablet in landscape
	if (!fromB && ((wW < 1024 && lastw < 1024) || (wW >= 1024 && lastw >= 1024))) return; // no change in size and called from size()
	if (pcMode) openTab(0, true);
	gId('buttonPcm').className = (pcMode) ? "active":"";
	gId('bot').style.height = (pcMode && !cfg.comp.pcmbot) ? "0":"auto";
	sCol('--bh', gId('bot').clientHeight + "px");
	_C.style.width = (pcMode || simplifiedUI)?'100%':'400%';
}

function mergeDeep(target, ...sources)
{
	if (!sources.length) return target;
	const source = sources.shift();

	if (isObj(target) && isObj(source)) {
		for (const key in source) {
			if (isObj(source[key])) {
				if (!target[key]) Object.assign(target, { [key]: {} });
				mergeDeep(target[key], source[key]);
			} else {
				Object.assign(target, { [key]: source[key] });
			}
		}
	}
	return mergeDeep(target, ...sources);
}

let activeTooltip = null;
function hideTooltip()
{
	d.querySelectorAll('.tooltip').forEach((tooltip)=>tooltip.remove());
	if (activeTooltip) {
		const title = activeTooltip.getAttribute("data-title");
		if (title !== null) activeTooltip.setAttribute("title", title);
		activeTooltip.removeAttribute("data-title");
		activeTooltip = null;
	}
}

function tooltip(cont=null)
{
	d.querySelectorAll((cont?cont+" ":"")+"[title]").forEach((element)=>{
		element.addEventListener("pointerover", ()=>{
			hideTooltip();
			// save title
			element.setAttribute("data-title", element.getAttribute("title"));
			const tooltip = d.createElement("span");
			tooltip.className = "tooltip";
			tooltip.textContent = element.getAttribute("title");

			// prevent default title popup
			element.removeAttribute("title");
			activeTooltip = element;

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
			if (activeTooltip === element) hideTooltip();
		});
	});
};

// Transforms the default UI into the simple UI
function simplifyUI() {
	// Create dropdown dialog
	function createDropdown(id, buttonText, dialogElements = null) {
		// Create dropdown dialog
		const dialog = d.createElement("dialog");
		// Move every dialogElement to the dropdown dialog or if none are given, move all children of the element with the given id
		if (dialogElements) {
			dialogElements.forEach((e) => {
				dialog.appendChild(e);
			});
		} else {
			while (gId(id).firstChild) {
				dialog.appendChild(gId(id).firstChild);
			}
		}

		// Create button for the dropdown
		const btn = d.createElement("button");
		btn.id = id + "btn";
		btn.classList.add("btn");
		btn.innerText = buttonText;
		function toggleDialog(e) {
			if (e.target != btn && e.target != dialog) return;
			if (dialog.open) {
				dialog.close();
				return;
			}
			// Prevent autofocus on dialog open
			dialog.inert = true;
			dialog.showModal();
			dialog.inert = false;
			clean(dialog.firstElementChild.children[1]);
			dialog.scrollTop = 0;
		};
		btn.addEventListener("click", toggleDialog);
		dialog.addEventListener("click", toggleDialog);

		// Add the dialog and button to the element with the given id
		gId(id).append(btn);
		gId(id).append(dialog);
	}

	// Check if the UI was already simplified
	if (gId("Colors").classList.contains("simplified")) return;

	// Disable PC Mode as it does not exist in simple UI
	if (pcMode) togglePcMode(true);
	_C.style.width = '100%'
	_C.style.setProperty('--n', 1);

	gId("Colors").classList.add("simplified");
	// Put effects below palett list
	gId("Colors").append(gId("fx"));
	gId("Colors").append(gId("sliders"));
	// Put segments before palette list
	gId("Colors").insertBefore(gId("segcont"), gId("pall"));
	// Put preset quick load before palette list and segemts
	gId("Colors").insertBefore(gId("pql"), gId("pall"));

	// Create dropdown for palette list
	createDropdown("palw", "Change palette");
	createDropdown("fx", "Change effect", [gId("fxFind"), gId("fxlist")]);

	// Hide palette label
	gId("pall").style.display = "none";
	gId("Colors").insertBefore(d.createElement("br"), gId("pall"));
	// Hide effect label
	gId("modeLabel").style.display = "none";

	// Hide buttons in top bar
	gId("buttonNl").style.display = "none";
	gId("buttonSync").style.display = "none";
	gId("buttonSr").style.display = "none";
	gId("buttonPcm").style.display = "none";

	// Hide bottom bar 
	gId("bot").style.display = "none";
	d.documentElement.style.setProperty('--bh', '0px');

	// Hide other tabs
	gId("Effects").style.display = "none";
	gId("Segments").style.display = "none";
	gId("Presets").style.display = "none";

	// Hide filter options
	gId("filters").style.display = "none";

	// Hide buttons for pixel art and custom palettes (add / delete)
	gId("btns").style.display = "none";
}

// Version reporting feature
var versionCheckDone = false;

function checkVersionUpgrade(info) {
	// Only check once per page load
	if (versionCheckDone) return;
	versionCheckDone = true;

	// Suppress feature if in AP mode (no internet connection available)
	if (info.wifi && info.wifi.ap) return;

	// Fetch version-info.json using existing /edit endpoint
	fetch(getURL('/edit?func=edit&path=/version-info.json'), {
		method: 'get'
	})
		.then(res => {
			if (res.status === 404) {
				// File doesn't exist - first install, show install prompt
				showVersionUpgradePrompt(info, null, info.ver);
				return null;
			}
			if (!res.ok) {
				throw new Error('Failed to fetch version-info.json');
			}
			return res.json();
		})
		.then(versionInfo => {
			if (!versionInfo) return; // 404 case already handled

			// Check if user opted out
			if (versionInfo.neverAsk) return;

			// Check if version has changed
			const currentVersion = info.ver;
			const storedVersion = versionInfo.version || '';

			if (storedVersion && storedVersion !== currentVersion) {
				// Version has changed
				if (versionInfo.alwaysReport) {
					// Automatically report if user opted in for always reporting
					reportUpgradeEvent(info, storedVersion, true);
				} else {
					// Show upgrade prompt
					showVersionUpgradePrompt(info, storedVersion, currentVersion);
				}
			} else if (!storedVersion) {
				// Empty version in file, show install prompt
				showVersionUpgradePrompt(info, null, currentVersion);
			}
		})
		.catch(e => {
			console.log('Failed to load version-info.json', e);
			// On error, save current version for next time
			if (info && info.ver) {
				updateVersionInfo(info.ver, false, false);
			}
		});
}

function showVersionUpgradePrompt(info, oldVersion, newVersion) {
	// Determine if this is an install or upgrade
	const isInstall = !oldVersion;

	// Create overlay and dialog
	const overlay = d.createElement('div');
	overlay.id = 'versionUpgradeOverlay';
	overlay.style.cssText = 'position:fixed;top:0;left:0;width:100%;height:100%;background:rgba(0,0,0,0.7);z-index:10000;display:flex;align-items:center;justify-content:center;';

	const dialog = d.createElement('div');
	dialog.style.cssText = 'background:var(--c-1);border-radius:10px;padding:25px;max-width:500px;margin:20px;box-shadow:0 4px 6px rgba(0,0,0,0.3);';

	// Build contextual message based on install vs upgrade
	const title = isInstall
		? '🎉 Thank you for installing WLED!'
		: '🎉 WLED Upgrade Detected!';

	const description = isInstall
		? `You are now running WLED <strong style="text-wrap: nowrap">${newVersion}</strong>.`
		: `Your WLED has been upgraded from <strong style="text-wrap: nowrap">${esc(oldVersion)}</strong> to <strong style="text-wrap: nowrap">${newVersion}</strong>.`;

	const question = 'Help make WLED better by sharing hardware details like chip type and LED count? This helps us understand how WLED is used and prioritize features — we never collect personal data or your activities.'

	dialog.innerHTML = `
		<h2 style="margin-top:0;color:var(--c-f);">${title}</h2>
		<p style="color:var(--c-f);">${description}</p>
		<p style="color:var(--c-f);">${question}</p>
		<p style="color:var(--c-f);font-size:0.9em;">
			<a href="https://kno.wled.ge/about/privacy-policy/" target="_blank" style="color:var(--c-6);">Learn more about what data is collected and why</a>
		</p>
		<div style="margin-top:15px;margin-bottom:15px;">
			<label style="display:flex;align-items:center;gap:8px;color:var(--c-f);cursor:pointer;">
				<input type="checkbox" id="versionSaveChoice" style="cursor:pointer;">
				<span>Save my choice for future updates</span>
			</label>
		</div>
		<div style="margin-top:20px;display:flex;flex-wrap:wrap;gap:8px;">
			<button id="versionReportYes" class="btn">Report update</button>
			<button id="versionReportNo" class="btn">Skip reporting</button>
		</div>
	`;

	overlay.appendChild(dialog);
	d.body.appendChild(overlay);

	// Add event listeners
	gId('versionReportYes').addEventListener('click', () => {
		const saveChoice = gId('versionSaveChoice').checked;
		d.body.removeChild(overlay);
		// Pass saveChoice as alwaysReport parameter
		reportUpgradeEvent(info, oldVersion, saveChoice);
	});

	gId('versionReportNo').addEventListener('click', () => {
		const saveChoice = gId('versionSaveChoice').checked;
		d.body.removeChild(overlay);
		if (saveChoice) {
			// Save "never ask" preference
			updateVersionInfo(newVersion, true, false);
			showToast('You will not be asked again.');
		} else {
			// Save current version to prevent re-prompting until version changes
			updateVersionInfo(newVersion, false, false);
		}
	});
}

function reportUpgradeEvent(info, oldVersion, alwaysReport) {
	showToast('Reporting upgrade...');
	const IR_TYPES = {
		0: null,           // not configured — omit field entirely
		1: "24-key",       // white 24-key remote
		2: "24-key-ct",    // white 24-key with CW, WW, CT+, CT- keys
		3: "40-key",       // blue 40-key remote
		4: "44-key",       // white 44-key remote
		5: "21-key",       // white 21-key remote
		6: "6-key",        // black 6-key learning remote
		7: "9-key",        // 9-key remote
		8: "json-remote",  // ir.json configurable remote
	};

	// Reuse the info argument and fetch only /json/cfg (serialize requests to avoid 503s on low-heap devices)
	const infoData = info;
	fetch(getURL('/json/cfg'), {method: 'get'})
		.then(res => res.ok ? res.json() : Promise.reject(new Error('Failed to fetch /json/cfg')))
		.then(cfgData => {
			// Map to UpgradeEventRequest structure per OpenAPI spec
			// Required fields: deviceId, version, previousVersion, releaseName, chip, ledCount, isMatrix, bootloaderSHA256
			const upgradeData = {
				deviceId: infoData.deviceId,                     // Use anonymous unique device ID
				version: infoData.ver || '',                     // Current version string
				previousVersion: oldVersion || '',               // Previous version from version-info.json
				releaseName: infoData.release || '',             // Release name (e.g., "WLED 0.15.0")
				chip: infoData.arch || '',                       // Chip architecture (esp32, esp8266, etc)
				ledCount: infoData.leds ? infoData.leds.count : 0,  // Number of LEDs
				isMatrix: !!(infoData.leds && infoData.leds.matrix),  // Whether it's a 2D matrix setup
				bootloaderSHA256: infoData.bootloaderSHA256 || '',   // Bootloader SHA256 hash
				brand: infoData.brand,                           // Device brand (always present)
				product: infoData.product,                       // Product name (always present)
				flashSize: infoData.flash,                       // Flash size (always present)
				repo: infoData.repo,                             // GitHub repository (always present)
				fsUsed: infoData.fs?.u,                          // Filesystem used space in kB
				fsTotal: infoData.fs?.t,                         // Filesystem total space in kB

				// LED hardware
				busCount:      cfgData.hw?.led?.ins?.length ?? 1,
				busTypes:      (cfgData.hw?.led?.ins ?? []).map(b => busTypeToString(b.type)),
				matrixWidth:   infoData.leds?.matrix?.w,
				matrixHeight:  infoData.leds?.matrix?.h,
				ledFeatures: [
					...(infoData.leds?.lc & 0x02               ? ["rgbw"] : []),
					...(infoData.leds?.lc & 0x04               ? ["cct"] : []),
					...((infoData.leds?.maxpwr ?? 0) > 0       ? ["abl"] : []),
					...(cfgData.hw?.led?.cr                    ? ["cct-from-rgb"] : []),
					...(cfgData.hw?.led?.cct                   ? ["white-balance"] : []),
					...((cfgData.light?.gc?.col ?? 1.0) > 1.0 || (cfgData.light?.gc?.bri ?? 1.0) > 1.0 ? ["gamma"] : []),
					...(cfgData.light?.aseg                    ? ["auto-segments"] : []),
					...((cfgData.light?.nl?.mode ?? 0) > 0     ? ["nightlight"] : []),
				],

				// peripherals (note: i2c/spi may reflect board defaults, not user-configured hardware)
				peripherals: [
					...((cfgData.hw?.relay?.pin ?? -1) >= 0                          ? ["relay"] : []),
					...((cfgData.hw?.btn?.ins ?? []).filter(b => b.type !== 0).length > 0 ? ["buttons"] : []),
					...((cfgData.eth?.type ?? 0) > 0                                 ? ["ethernet"] : []),
					...((cfgData.if?.live?.dmx?.inputRxPin ?? 0) > 0                 ? ["dmx-input"] : []),
					...((cfgData.hw?.ir?.type ?? 0) > 0                              ? ["ir-remote"] : []),
				],
				buttonCount: (cfgData.hw?.btn?.ins ?? []).filter(b => b.type !== 0).length,

				// integrations
				integrations: [
					...(cfgData.if?.hue?.en                    ? ["hue"] : []),
					...(cfgData.if?.mqtt?.en                   ? ["mqtt"] : []),
					...(cfgData.if?.va?.alexa                  ? ["alexa"] : []),
					...(cfgData.if?.sync?.send?.en             ? ["wled-sync"] : []),
					...(cfgData.nw?.espnow                     ? ["esp-now"] : []),
					...(cfgData.if?.sync?.espnow               ? ["esp-now-sync"] : []),
				],

				// usermods
				usermods:    Object.keys(cfgData.um ?? {}),
				usermodIds:  infoData.um ?? [],
			  };

			// IR remote — only include if configured
			const irType = IR_TYPES[cfgData.hw?.ir?.type ?? 0];
			if (irType) upgradeData.irRemoteType = irType;

			// Add optional fields if available
			if (infoData.psrSz !== undefined) upgradeData.psramSize = infoData.psrSz;  // Total PSRAM size in MB; can be 0


			// Make AJAX call to postUpgradeEvent API
			return fetch('https://usage.wled.me/api/usage/upgrade', {
				method: 'POST',
				headers: {
					'Content-Type': 'application/json'
				},
				body: JSON.stringify(upgradeData)
			});
		})
		.then(res => {
			if (res.ok) {
				if (alwaysReport) {
					showToast('Thank you! Future upgrades will be reported automatically.');
				} else {
					showToast('Thank you for reporting!');
				}
				updateVersionInfo(info.ver, false, !!alwaysReport);
			} else {
				showToast('Report failed. Please try again later.', true);
				// Do NOT update version info on failure - user will be prompted again
			}
		})
		.catch(e => {
			console.log('Failed to report upgrade', e);
			showToast('Report failed', true);
			updateVersionInfo(info.ver, false, !!alwaysReport);
		});
}

function busTypeToString(t) {
	if (t === 0)                       return "none";
	if (t === 40)                      return "on-off";
	if (t >= 16 && t <= 39)            return "digital";      // WS2812, SK6812, etc.
	if (t >= 41 && t <= 47)            return "pwm";          // analog RGB/CCT/single
	if (t >= 48 && t <= 63)            return "digital-spi";  // APA102, WS2801, etc.
	if (t >= 64 && t <= 71)            return "hub75";        // HUB75 matrix panels
	if (t >= 80 && t <= 95)            return "network";      // DDP, E1.31, ArtNet
	return "unknown";
}

function updateVersionInfo(version, neverAsk, alwaysReport) {
	const versionInfo = {
		version: version,
		neverAsk: neverAsk,
		alwaysReport: !!alwaysReport
	};

	// Create a Blob with JSON content and use /upload endpoint
	const blob = new Blob([JSON.stringify(versionInfo)], {type: 'application/json'});
	const formData = new FormData();
	formData.append('data', blob, 'version-info.json');

	fetch(getURL('/upload'), {
		method: 'POST',
		body: formData
	})
		.then(res => res.text())
		.then(data => {
			console.log('Version info updated', data);
		})
		.catch(e => {
			console.log('Failed to update version-info.json', e);
		});
}

size();
_C.style.setProperty('--n', N);

window.addEventListener('resize', size, true);
window.addEventListener('hashchange', handleLocationHash);

_C.addEventListener('mousedown', lock, false);
_C.addEventListener('touchstart', lock, false);

_C.addEventListener('mouseout', move, false);
_C.addEventListener('mouseup', move, false);
_C.addEventListener('touchend', move, false);
