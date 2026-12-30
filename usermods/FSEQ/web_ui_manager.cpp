#include "wled.h"
#include "web_ui_manager.h"
#include "usermod_fseq.h"
#include "fseq_file_utils.h"
#include "fseq_player.h"

struct UploadContext {
  File* file;
  String path; // final name, data is written to a temporary file first
  bool error;
  int statusCode;
  const char* message;

  UploadContext()
    : file(nullptr),
      path(),
      error(false),
      statusCode(500),
      message("Failed to open file for writing") {}
};

static bool isUnsafeSdPath(const String& path) {
  if (path.length() == 0) return true;
  if (path.indexOf("..") >= 0) return true;
  if (path.indexOf('\\') >= 0) return true;
  return false;
}

// Closes the file and frees the context. The temporary file is removed if it was not moved to its final name.
static void releaseUpload(AsyncWebServerRequest *request) {
  UploadContext* ctx = static_cast<UploadContext*>(request->_tempObject);
  if (!ctx) return;
  request->_tempObject = nullptr;

  const bool opened = ctx->file != nullptr;
  if (ctx->file) {
    if (*(ctx->file)) ctx->file->close();
    delete ctx->file;
  }
  if (opened) SD_ADAPTER.remove(FSEQ_tempPath(ctx->path));
  delete ctx;
}

static String normalizeSdPath(String path) {
  path.trim();
  if (!path.startsWith("/")) path = "/" + path;
  return path;
}

static const char PAGE_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<title>WLED FSEQ SD Manager</title>
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<meta name="theme-color" content="#111111">

<style>
:root {
  --bg: #111;
  --card: #1b1b1b;
  --accent: #ff9800;
  --danger: #ff5c5c;
  --text: #eee;
  --text-dim: #aaa;
  --radius: 10px;
}

* { box-sizing:border-box; }

body { margin:0 auto; max-width:800px; background:var(--bg); color:var(--text); font-family:Arial, Helvetica, sans-serif; }

header {
  display:flex; align-items:center; padding:12px;
  background:#000; border-bottom:1px solid #222;
}

header h1 {
  flex:1; font-size:18px; margin:0 60px 0 0;
  text-align:center; letter-spacing:1px;
}

h3 { margin:0 0 8px; }

.card {
  background:var(--card); padding:15px;
  margin:15px; border-radius:var(--radius);
  box-shadow:0 0 10px #000;
}

ul { list-style:none; padding:0; margin:0; }

li { padding:12px 0; border-top:1px solid #333; font-size:15px; }

.row { display:flex; gap:12px; align-items:baseline; }
.name { overflow-wrap:anywhere; }

.num {
  flex:none; width:30px; text-align:right;
  color:var(--accent); font-size:20px; font-weight:bold;
}
.num.auto { color:var(--text-dim); font-weight:normal; }

.info, .meta { font-size:13px; line-height:1.5; color:var(--text-dim); }
.info { margin:0 0 10px; }
.hint { color:var(--accent); }
.warn { font-size:13px; line-height:1.5; color:var(--danger); }

.actions { margin:6px 0 0 42px; display:flex; flex-wrap:wrap; gap:8px; }

.btn {
  padding:8px 14px; border-radius:var(--radius);
  border:1px solid var(--accent);
  background:transparent; color:var(--accent);
  cursor:pointer; font-size:14px;
}
.btn:hover, .btn.on { background:var(--accent); color:#000; }
.btn.del { border-color:var(--danger); color:var(--danger); }
.btn.del:hover { background:var(--danger); color:#000; }
.btn:disabled { opacity:.35; cursor:default; background:transparent; color:var(--text-dim); border-color:var(--text-dim); }

select, input[type=text] {
  padding:8px; font-size:16px; color:var(--text);
  background:#222; border:1px solid #555; border-radius:var(--radius);
}
select { max-width:100%; }
input[type=text] { flex:1 1 180px; min-width:0; }

.bar { background:#333; border-radius:var(--radius); overflow:hidden; height:12px; margin-bottom:8px; }
.bar div { height:100%; width:0; background:var(--accent); transition:width .2s; }

.drop { display:block; padding:24px 12px; margin-bottom:10px; text-align:center; cursor:pointer; border:2px dashed #555; border-radius:var(--radius); }
.drop.over, .drop:hover { border-color:var(--accent); }
.drop input { position:absolute; opacity:0; width:1px; height:1px; }
.drop:focus-within { border-color:var(--accent); }
</style>

<script>
const $=id=>document.getElementById(id);
let files=[];      // all files in the SD root
let effectId=0;    // FSEQ Player effect
let testing='';    // name of the file that is tested
let savedState;    // WLED state before the test

function add(parent,tag,cls,text){
  const e=document.createElement(tag);
  if(cls)e.className=cls;
  if(text!==undefined)e.textContent=text;
  parent.appendChild(e);
  return e;
}

function button(parent,text,cls,action){
  const b=add(parent,'button','btn '+cls,text);
  b.onclick=action;
  return b;
}

// same rules as FSEQ_numberOf() and FSEQ_nameWithoutNumber()
const numberOf=n=>/^([0-2]\d|3[01])[_\- ][^.]/.test(n)?n.slice(0,2):'';
const withoutNumber=n=>numberOf(n)?n.slice(3):n;
const isSequence=n=>/\.fseq$/i.test(n);
const same=(a,b)=>a.toLowerCase()===b.toLowerCase();

function size(kb){
  if(kb<1000)return Math.ceil(kb)+' KB';
  if(kb<1e6)return (kb/1024).toFixed(1)+' MB';
  return (kb/1048576).toFixed(1)+' GB';
}

function duration(ms){
  const s=Math.round(ms/1000);
  return Math.floor(s/60)+':'+String(s%60).padStart(2,'0');
}

// Shortly after a test the file is still open (status 423), then the request is repeated.
async function repeatWhileOpen(request){
  for(let tries=0;;tries++){
    const r=await request();
    if(r.status===200)return;
    if(r.status!==423||tries>7)throw new Error(r.message||'HTTP '+r.status);
    await new Promise(done=>setTimeout(done,500));
  }
}

const change=(action,params)=>repeatWhileOpen(async()=>{
  const r=await fetch('/api/sd/'+action,{method:'POST',body:new URLSearchParams(params)});
  return {status:r.status,message:await r.text()};
});

async function loadList(){
  try{
    const r=await fetch('/api/sd/list');
    if(!r.ok)throw new Error(await r.text());
    const data=await r.json();
    files=data.files;
    effectId=data.effect;
    showStorage(data.usedKB,data.totalKB);
    showFiles();
  }catch(e){
    $('fseqList').textContent='';
    const li=add($('fseqList'),'li');
    add(li,'div','warn','The files could not be loaded. '+e.message);
    button(li,'Try again','',loadList);
  }
}

function showStorage(used,total){
  const percent=total?used/total*100:0;
  $('storageBar').style.width=percent+'%';
  $('storageText').textContent=size(used)+' of '+size(total)+' used ('+percent.toFixed(1)+'%)';
}

function showFiles(){
  const byPosition=(a,b)=>(a.index<0)-(b.index<0)||a.index-b.index||a.name.localeCompare(b.name);
  const sequences=files.filter(f=>isSequence(f.name)).sort(byPosition);
  const others=files.filter(f=>!isSequence(f.name));

  $('fseqList').textContent='';
  sequences.forEach(showSequence);
  if(!sequences.length)add($('fseqList'),'li','meta','No FSEQ files on the SD card yet.');
  $('autoHint').hidden=!sequences.some(f=>!numberOf(f.name));

  $('otherList').textContent='';
  others.forEach(f=>{
    const li=add($('otherList'),'li');
    add(li,'div','name',f.name);
    add(li,'div','meta',size(f.size)+(/\.xlz$/i.test(f.name)?', is unpacked at the next restart':''));
    const actions=add(li,'div','actions');
    actions.style.marginLeft=0;
    button(actions,'Delete','del',()=>deleteFile(f.name));
  });
  $('others').hidden=!others.length;
}

function showSequence(f){
  const li=add($('fseqList'),'li');
  const number=numberOf(f.name);
  const row=add(li,'div','row');
  add(row,'div','num'+(number?'':' auto'),f.index<0?'\u2013':number||f.index);
  const text=add(row,'div');
  add(text,'div','name',f.name);
  add(text,'div','meta',(f.error?[]:[duration(f.ms),f.fps+' fps',f.leds+' LEDs']).concat(size(f.size)).join(' \u00b7 '));
  if(f.error)add(text,'div','warn','Does not play: '+f.error);
  if(f.index<0)add(text,'div','warn',number
    ?'Number '+number+' is used twice. Give this file another number.'
    :'All 32 slider positions are in use. FPP can still play this file.');

  const actions=add(li,'div','actions');
  const active=testing===f.name;
  const test=button(actions,active?'Stop':'Test',active?'on':'',()=>active?stopTest():startTest(f));
  test.disabled=!active&&(f.index<0||!!f.error);
  button(actions,'Rename','',()=>showRename(li,actions,f));
  button(actions,'Delete','del',()=>deleteFile(f.name));
}

function showRename(li,actions,f){
  actions.hidden=true;
  actions.style.display='none';
  const number=numberOf(f.name);
  const form=add(li,'form','actions');
  const select=add(form,'select');
  select.setAttribute('aria-label','Number');
  add(select,'option','','No number').value='';
  for(let i=0;i<32;i++){
    const n=String(i).padStart(2,'0');
    const owner=files.find(o=>o!==f&&isSequence(o.name)&&numberOf(o.name)===n);
    const option=add(select,'option','',n+(owner?' - used by '+withoutNumber(owner.name).slice(0,-5):''));
    option.value=n;
    option.disabled=!!owner&&n!==number;
  }
  select.value=number;
  const input=add(form,'input');
  input.type='text';
  input.required=true;
  input.setAttribute('aria-label','Name');
  input.value=withoutNumber(f.name).slice(0,-5);
  input.maxLength=56;
  add(form,'button','btn','Save');
  const cancel=button(form,'Cancel','',showFiles);
  cancel.type='button';
  const message=add(li,'div','warn');
  input.focus();

  form.onsubmit=async e=>{
    e.preventDefault();
    const separator=number?f.name[2]:'_';
    const name=(select.value?select.value+separator:'')+input.value.trim()+'.fseq';
    if(name===f.name){ showFiles(); return; }
    message.textContent='';
    try{
      if(testing===f.name)await stopTest();
      await change('rename',{path:'/'+f.name,name:name});
      loadList();
    }catch(err){ message.textContent=err.message; }
  };
}

async function deleteFile(name){
  if(!confirm('Delete '+name+'?'))return;
  try{
    if(testing===name)await stopTest();
    await change('delete',{path:'/'+name});
  }catch(e){ alert('Delete failed: '+e.message); }
  loadList();
}

function setState(state,leaving){
  return fetch('/json/state',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(state),keepalive:!!leaving});
}

// Plays the file with the FSEQ Player effect on the selected segments. The state before is kept for stopTest().
async function startTest(f){
  try{
    if(!savedState)savedState=await (await fetch('/json/state')).json();
    let segments=savedState.seg.filter(s=>s.sel);
    if(!segments.length)segments=savedState.seg;
    await setState({on:true,tt:0,seg:segments.map(s=>({id:s.id,on:true,frz:false,fx:effectId,c3:f.index,o1:true,o2:false,o3:false}))});
    testing=f.name;
    showFiles();
  }catch(e){ alert('Test failed: '+e.message); }
}

async function stopTest(leaving){
  if(!savedState)return;
  const s=savedState;
  savedState=undefined;
  testing='';
  const preset=s.pl>0?s.pl:s.ps; // a playlist or preset is started again, otherwise the settings are written back
  const request=setState(preset>0?{ps:preset,on:s.on}:{on:s.on,tt:0,seg:s.seg.map(g=>(
    {id:g.id,on:g.on,frz:g.frz,fx:g.fx,sx:g.sx,ix:g.ix,pal:g.pal,c1:g.c1,c2:g.c2,c3:g.c3,o1:g.o1,o2:g.o2,o3:g.o3}))},leaving);
  if(leaving)return;
  showFiles();
  await request;
}

function sendFile(file,progress){
  return new Promise((done,failed)=>{
    const data=new FormData();
    data.append('upload',file);
    const xhr=new XMLHttpRequest();
    xhr.open('POST','/api/sd/upload');
    xhr.upload.onprogress=e=>{ if(e.lengthComputable)progress(e.loaded/e.total); };
    xhr.onload=()=>done({status:xhr.status,message:xhr.responseText});
    xhr.onerror=()=>failed(new Error('no connection'));
    xhr.send(data);
  });
}

async function upload(list){
  const queue=[...list];
  if(!queue.length||$('fileInput').disabled)return;

  // same rule as FSEQ_uploadTarget()
  const target=n=>files.find(f=>same(f.name,n))||
    (isSequence(n)&&!numberOf(n)&&files.find(f=>isSequence(f.name)&&same(withoutNumber(f.name),n)));
  const replaced=queue.map(q=>target(q.name)).filter(f=>f).map(f=>f.name);
  if(replaced.length&&!confirm('Replace these files on the SD card?\n\n'+replaced.join('\n')))return;

  $('fileInput').disabled=true;
  $('uploadErrors').textContent='';
  await stopTest();
  let done=0;
  for(const [i,file] of queue.entries()){
    const show=part=>{
      $('uploadBar').style.width=(i+part)/queue.length*100+'%';
      $('uploadText').textContent='Uploading '+(i+1)+' of '+queue.length+': '+file.name+' ('+Math.round(part*100)+'%)';
    };
    show(0);
    try{ await repeatWhileOpen(()=>sendFile(file,show)); done++; }
    catch(e){ add($('uploadErrors'),'div','',file.name+': '+e.message); }
  }
  $('uploadBar').style.width=done===queue.length?'100%':'0';
  $('uploadText').textContent=done+' of '+queue.length+(queue.length===1?' file':' files')+' uploaded';
  $('fileInput').disabled=false;
  $('fileInput').value='';
  loadList();
}

document.addEventListener('DOMContentLoaded',()=>{
  const drop=$('drop');
  $('fileInput').onchange=e=>upload(e.target.files);
  drop.ondragover=e=>{ e.preventDefault(); drop.classList.add('over'); };
  drop.ondragleave=()=>drop.classList.remove('over');
  drop.ondrop=e=>{ e.preventDefault(); drop.classList.remove('over'); upload(e.dataTransfer.files); };
  loadList();
});
window.addEventListener('pagehide',()=>stopTest(true));
</script>
</head>

<body>

<header>
  <button class="btn" onclick="location.href='/'">&#9664; Back</button>
  <h1>FSEQ SD Manager</h1>
</header>

<div class="card">
  <h3>FSEQ Files</h3>
  <p class="info">The number is the position of the <b>File number</b> slider in the <b>FSEQ Player</b> effect.
    Start each file name with two digits, for example <b>02_Song.fseq</b>. Then it is always number 2, on every device.</p>
  <p class="info hint" id="autoHint" hidden>Files with a grey number have no number in their name.
    Their position can change when files are added or deleted. Use <b>Rename</b> to give them a fixed number.</p>
  <ul id="fseqList"></ul>
</div>

<div class="card">
  <h3>Upload</h3>
  <label class="drop" id="drop">Choose files or drop them here<input type="file" id="fileInput" multiple></label>
  <div class="bar"><div id="uploadBar"></div></div>
  <div class="meta" id="uploadText"></div>
  <div class="warn" id="uploadErrors"></div>
</div>

<div class="card">
  <h3>SD Storage</h3>
  <div class="bar"><div id="storageBar"></div></div>
  <div class="meta" id="storageText"></div>
</div>

<div class="card" id="others" hidden>
  <h3>Other SD Files</h3>
  <ul id="otherList"></ul>
</div>

<div class="card">
  <h3>Good to know</h3>
  <p class="info">
    <b>Presets</b> store the number, not the name. If you change a number, adjust the presets that use it.<br>
    <b>FPP and xLights</b> do not need the number. They find <b>02_Song.fseq</b> also as <b>Song.fseq</b>, and a new upload keeps the number.<br>
    <b>Test</b> plays the file on the selected segments. <b>Stop</b> brings back what was shown before.
  </p>
</div>

</body>
</html>
)rawliteral";

void WebUIManager::registerEndpoints() {

  server.on("/fsequi", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send_P(200, "text/html", PAGE_HTML);
  });

  server.on("/api/sd/list", HTTP_GET, [](AsyncWebServerRequest *request) {
    File root = SD_ADAPTER.open("/");
    if (!root || !root.isDirectory()) {
      request->send(503, "text/plain", "No SD card found");
      return;
    }

    // written file by file, so that the number of files is not limited by a JSON document
    AsyncResponseStream *response = request->beginResponseStream("application/json");
    response->printf("{\"effect\":%u,\"usedKB\":%lu,\"totalKB\":%lu,\"files\":[", UsermodFseq::fseqEffectId,
                     (unsigned long)(SD_ADAPTER.usedBytes() / 1024), (unsigned long)(SD_ADAPTER.totalBytes() / 1024));
    bool first = true;
    for (File file = root.openNextFile(); file; file = root.openNextFile()) {
      if (!file.isDirectory()) {
        String name = file.name();
        name = name.substring(name.lastIndexOf('/') + 1);

        StaticJsonDocument<768> entry;
        entry["name"] = name;
        entry["size"] = file.size() / 1024.0f;
        if (FSEQ_hasExtension(name, ".fseq")) {
          entry["index"] = FSEQ_getPosition("/" + name);
          FSEQPlayer::FileHeader header;
          const char *error = FSEQPlayer::readHeader(file, header);
          if (error) {
            entry["error"] = error;
          } else {
            entry["ms"] = header.frame_count * header.step_time;
            entry["fps"] = 1000 / header.step_time;
            entry["leds"] = header.channel_count / 3;
          }
        }
        if (!first) response->print(',');
        serializeJson(entry, *response);
        first = false;
      }
      file.close();
    }
    response->print("]}");
    request->send(response);
  });

  server.on("/api/fseq/list", HTTP_GET, [](AsyncWebServerRequest *request) {
    AsyncResponseStream *response = request->beginResponseStream("application/json");
    response->print('[');
    bool first = true;
    for (uint8_t position = 0; position < FSEQ_SLIDER_POSITIONS; position++) {
      String path;
      if (!FSEQ_getFileAtPosition(position, path)) continue;
      StaticJsonDocument<512> entry;
      entry["index"] = position;
      entry["name"] = path;
      if (!first) response->print(',');
      serializeJson(entry, *response);
      first = false;
    }
    response->print(']');
    request->send(response);
  });

  server.on(
    "/api/sd/upload", HTTP_POST,
    [](AsyncWebServerRequest *request) {
      UploadContext* ctx = static_cast<UploadContext*>(request->_tempObject);

      if (ctx && !ctx->error && ctx->file && *(ctx->file)) {
        ctx->file->close();
        if (!FSEQ_commitTempFile(ctx->path)) {
          ctx->error = true;
          ctx->message = "Upload could not be saved";
        }
      } else if (ctx) {
        ctx->error = true;
      }

      if (!ctx || ctx->error) {
        request->send(ctx ? ctx->statusCode : 400, "text/plain", ctx ? ctx->message : "No file received");
      } else {
        request->send(200, "text/plain", "Upload complete");
      }

      releaseUpload(request);
    },
    [](AsyncWebServerRequest *request, String filename, size_t index,
       uint8_t *data, size_t len, bool final) {
      UploadContext* ctx = static_cast<UploadContext*>(request->_tempObject);

      if (index == 0) {
        releaseUpload(request); // only one file per request
        ctx = new UploadContext();
        request->_tempObject = ctx;
        request->onDisconnect([request]() { releaseUpload(request); }); // sender disappeared

        if (const char* reason = FSEQ_denyFileChange(request, ctx->statusCode)) {
          ctx->error = true;
          ctx->message = reason;
          return;
        }

        if (isUnsafeSdPath(filename)) {
          ctx->error = true;
          ctx->statusCode = 400;
          ctx->message = "Invalid path";
          return;
        }

        filename = normalizeSdPath(filename);

        if (filename == "/") {
          ctx->error = true;
          ctx->statusCode = 400;
          ctx->message = "Invalid filename";
          return;
        }

        ctx->path = FSEQ_uploadTarget(filename); // an existing file keeps its number
        if (FSEQPlayer::isFileInUse(ctx->path)) {
          ctx->error = true;
          ctx->statusCode = 423;
          ctx->message = "The file is playing, stop it first";
          return;
        }

        if (FSEQ_prepareTempDir()) ctx->file = new File(SD_ADAPTER.open(FSEQ_tempPath(ctx->path), FILE_WRITE));

        if (!ctx->file || !*(ctx->file)) {
          ctx->error = true;
          ctx->statusCode = 500;
          ctx->message = "Failed to open file for writing";
        }
      }

      if (!ctx || ctx->error || !ctx->file || !*(ctx->file))
        return;

      const size_t written = ctx->file->write(data, len);
      if (written != len) {
        ctx->error = true;
        ctx->statusCode = 500;
        ctx->message = "Failed to write upload data";
      }
    }
  );

  server.on("/api/sd/delete", HTTP_POST, [](AsyncWebServerRequest *request) {
    int statusCode = 403;
    if (const char* reason = FSEQ_denyFileChange(request, statusCode)) {
      request->send(statusCode, "text/plain", reason);
      return;
    }

    if (!request->hasArg("path")) {
      request->send(400, "text/plain", "Missing path");
      return;
    }

    String path = request->arg("path");

    if (isUnsafeSdPath(path)) {
      request->send(400, "text/plain", "Invalid path");
      return;
    }

    path = normalizeSdPath(path);

    if (path == "/") {
      request->send(400, "text/plain", "Invalid path");
      return;
    }

    if (!SD_ADAPTER.exists(path.c_str())) {
      request->send(404, "text/plain", "File not found");
      return;
    }

    if (FSEQPlayer::isFileInUse(path)) {
      request->send(423, "text/plain", "The file is playing, stop it first");
      return;
    }

    bool res = SD_ADAPTER.remove(path.c_str());
    if (res) FSEQ_invalidateFileIndexCache();
    request->send(res ? 200 : 500, "text/plain", res ? "File deleted" : "Delete failed");
  });

  server.on("/api/sd/rename", HTTP_POST, [](AsyncWebServerRequest *request) {
    int statusCode = 403;
    if (const char* reason = FSEQ_denyFileChange(request, statusCode)) {
      request->send(statusCode, "text/plain", reason);
      return;
    }

    const String path = normalizeSdPath(request->arg("path"));
    const String name = normalizeSdPath(request->arg("name"));
    if (isUnsafeSdPath(path) || path.lastIndexOf('/') > 0) {
      request->send(400, "text/plain", "Invalid path");
      return;
    }

    String message;
    FSEQ_renameFile(path, name, statusCode, message);
    request->send(statusCode, "text/plain", message);
  });
}
