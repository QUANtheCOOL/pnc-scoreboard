// The phone control page (served by the scoreboard). Edit the HTML between the PNCPAGE markers.
#pragma once
const char PAGE_HTML[] PROGMEM = R"PNCPAGE(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#0a0a0a"><meta name="apple-mobile-web-app-capable" content="yes">
<meta name="mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-status-bar-style" content="black-translucent">
<meta name="apple-mobile-web-app-title" content="Scoreboard">
<link rel="icon" href="/icon.svg"><link rel="apple-touch-icon" href="/icon.png">
<title>PNC Park Scoreboard</title>
<style>
:root{--bg:#0a0a0a;--card:#151515;--line:#262626;--gold:#FDB827;--txt:#f4f4f4;--mut:#9b9b9b;--red:#ff5a5f;--grn:#3ddc84}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
html{background:var(--bg)}
body{margin:0;color:var(--txt);font:16px/1.4 -apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,Helvetica,Arial,sans-serif;padding:env(safe-area-inset-top) env(safe-area-inset-right) 90px env(safe-area-inset-left);background:radial-gradient(120% 60% at 50% -10%,#2b2209 0%,#0a0a0a 55%) no-repeat}
.wrap{max-width:520px;margin:0 auto;padding:14px 16px}
header{display:flex;align-items:center;gap:12px;padding:10px 2px 18px}
.logo{width:46px;height:46px;border-radius:13px;background:var(--gold);color:#000;display:grid;place-items:center;font:900 28px/1 Georgia,"Times New Roman",serif;box-shadow:0 6px 20px #fdb82740}
h1{font-size:19px;margin:0;letter-spacing:.3px}
.sub{color:var(--mut);font-size:13px}
.board{background:#000;border:1px solid #2a2a2a;border-radius:20px;padding:18px 18px 14px;position:relative;overflow:hidden;box-shadow:0 14px 40px #000a}
.board:before{content:"";position:absolute;inset:0;background:radial-gradient(#ffffff0c 1px,transparent 1.6px) 0 0/5px 5px;pointer-events:none}
.tag{display:inline-block;font-size:11px;font-weight:800;letter-spacing:1.6px;text-transform:uppercase;color:#000;background:var(--gold);padding:4px 9px;border-radius:7px}
.tag.live{background:var(--red);color:#fff;animation:p 1.6s infinite}
@keyframes p{50%{opacity:.55}}
.big{font:800 27px/1.18 ui-monospace,"SF Mono",Menlo,Consolas,monospace;color:var(--gold);margin:12px 0 4px;text-shadow:0 0 14px #fdb82766;word-break:break-word}
.l2{color:#d6d6d6;font-size:15px;min-height:21px}
.foot{display:flex;align-items:center;gap:7px;color:var(--mut);font-size:12.5px;margin-top:14px;padding-top:12px;border-top:1px dashed #262626}
.dot{width:8px;height:8px;border-radius:50%;background:var(--grn);box-shadow:0 0 8px var(--grn);flex:none}
.dot.red{background:var(--red);box-shadow:0 0 8px var(--red)}
h2{font-size:12px;letter-spacing:1.6px;text-transform:uppercase;color:var(--mut);margin:28px 4px 10px;font-weight:700}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:10px}
.btn{appearance:none;font:inherit;border-radius:18px;padding:16px 14px;font-weight:700;font-size:15.5px;color:var(--txt);background:var(--card);border:1px solid var(--line);text-align:left;display:flex;flex-direction:column;justify-content:space-between;gap:10px;min-height:92px;cursor:pointer;transition:transform .08s,background .2s}
.btn:active{transform:scale(.96);background:#1f1f1f}
.btn .i{font-size:26px;line-height:1}
.btn.hero{grid-column:1/-1;background:var(--gold);color:#000;border-color:var(--gold);flex-direction:row;align-items:center;justify-content:center;gap:12px;min-height:68px;font-size:18px;box-shadow:0 8px 24px #fdb82733}
.btn.hero .i{font-size:20px}
.btn:disabled{opacity:.4}
.note{color:var(--mut);font-size:13px;margin:8px 4px 0}
.card{background:var(--card);border:1px solid var(--line);border-radius:18px;padding:4px 16px}
.row{display:flex;align-items:center;justify-content:space-between;gap:12px;padding:14px 0;border-bottom:1px solid var(--line)}
.row:last-child{border-bottom:0}
.row.col{flex-direction:column;align-items:stretch}
.lab{font-weight:650}
.hint{display:block;color:var(--mut);font-size:13px;font-weight:400;margin-top:2px}
select,input[type=text],input[type=number],input[type=password],input[type=url],input[type=tel]{background:#0c0c0c;color:var(--txt);border:1px solid #333;border-radius:12px;padding:11px 12px;font:inherit;font-size:16px;min-width:0;max-width:100%}
select{-webkit-appearance:none;appearance:none;padding-right:32px;background-image:linear-gradient(45deg,transparent 50%,var(--gold) 50%),linear-gradient(135deg,var(--gold) 50%,transparent 50%);background-position:calc(100% - 17px) 52%,calc(100% - 12px) 52%;background-size:5px 5px;background-repeat:no-repeat}
input:focus,select:focus{outline:2px solid var(--gold);border-color:transparent}
.pair{display:flex;align-items:center;gap:8px;color:var(--mut)}
.slider{display:flex;align-items:center;gap:12px}
.slider span{min-width:44px;text-align:right;font-weight:800;color:var(--gold)}
input[type=range]{flex:1;accent-color:var(--gold);height:34px;margin:0}
.kv{display:flex;justify-content:space-between;gap:14px;padding:12px 0;border-bottom:1px solid var(--line);font-size:14.5px}
.kv:last-child{border-bottom:0}
.kv span:first-child{color:var(--mut)}
.kv span:last-child{text-align:right;word-break:break-word}
details{margin-top:28px}
summary{list-style:none;cursor:pointer;color:var(--mut);font-size:12px;letter-spacing:1.6px;text-transform:uppercase;font-weight:700;padding:4px}
summary::-webkit-details-marker{display:none}
summary:after{content:" +";color:var(--gold)}
details[open] summary:after{content:" \2212"}
.sbtn{appearance:none;font:inherit;font-weight:750;font-size:15px;border-radius:12px;padding:12px 16px;border:1px solid #3a3a3a;background:#1d1d1d;color:var(--txt);cursor:pointer;white-space:nowrap}
.sbtn.gold{background:var(--gold);color:#000;border-color:var(--gold)}
.sbtn.warn{color:var(--red);border-color:#4a2224;background:#1c1212}
.sbtn:active{transform:scale(.97)}
.line{display:flex;gap:8px}.line>input,.line>select{flex:1}
.bar{height:10px;background:#222;border-radius:9px;overflow:hidden;margin-top:10px}.bar i{display:block;height:100%;width:0;background:var(--gold);transition:width .25s}
.msg{font-size:14px;color:#d6d6d6;margin-top:8px;min-height:20px}
.file{display:block;border:1.5px dashed #444;border-radius:14px;padding:16px;text-align:center;color:var(--mut);cursor:pointer}
.file input{display:none}
.toggle{position:relative;width:52px;height:32px;flex:none}
.toggle input{opacity:0;width:0;height:0}
.toggle i{position:absolute;inset:0;background:#333;border-radius:20px;transition:.2s}
.toggle i:before{content:"";position:absolute;width:26px;height:26px;left:3px;top:3px;background:#fff;border-radius:50%;transition:.2s}
.toggle input:checked+i{background:var(--gold)}
.toggle input:checked+i:before{transform:translateX(20px)}
.toast{position:fixed;left:50%;bottom:calc(22px + env(safe-area-inset-bottom));transform:translate(-50%,140px);background:var(--gold);color:#000;font-weight:800;padding:13px 20px;border-radius:999px;transition:transform .28s cubic-bezier(.2,.9,.3,1.2);box-shadow:0 10px 30px #000c;z-index:9;max-width:92vw;text-align:center}
.toast.bad{background:var(--red);color:#fff}
.toast.show{transform:translate(-50%,0)}
.off{background:#2a1214;border:1px solid #5a2326;color:#ffb3b5;border-radius:14px;padding:12px 14px;margin-bottom:12px;font-size:14px}
[hidden]{display:none!important}
</style></head><body><div class="wrap">
<header><div class="logo">P</div><div><h1>PNC Park Scoreboard</h1><div class="sub">Let's Go Bucs!</div></div></header>
<div class="off" id="off" hidden>Can't reach the scoreboard. Make sure this phone is on the same Wi-Fi.</div>
<div class="board"><span class="tag" id="tag">...</span><div class="big" id="l1">Loading</div><div class="l2" id="l2"></div>
<div class="foot"><span class="dot" id="dot"></span><span id="when">Connecting...</span></div></div>

<h2>Show it off</h2>
<div class="grid">
<button class="btn hero" id="replay" data-do="replay"><span class="i">&#9654;</span><b>Replay the last win</b></button>
<button class="btn" data-do="fireworks"><span class="i">&#127878;</span>Fireworks show</button>
<button class="btn" data-do="hr"><span class="i">&#128165;</span>Home run</button>
<button class="btn" data-do="slam"><span class="i">&#127942;</span>Grand slam</button>
<button class="btn" data-do="run"><span class="i">&#9918;</span>Run scores</button>
</div>
<div class="note" id="lastwin"></div>

<h2>Lights</h2>
<div class="card">
<div class="row col"><div class="lab">Brightness</div><div class="slider"><input type="range" id="bright" min="5" max="100" step="1"><span id="brightv"></span></div></div>
<div class="row"><div class="lab">Night mode<span class="hint">LEDs rest unless a game is on</span></div><div class="pair"><select id="qa"></select><span>to</span><select id="qb"></select></div></div>
<div class="row"><div class="lab">Auto replay<span class="hint">When no game is on</span></div><select id="replayEvery"><option value="0">Off</option><option value="30">Every 30 min</option><option value="60">Every hour</option><option value="120">Every 2 hours</option><option value="180">Every 3 hours</option><option value="360">Every 6 hours</option></select></div>
</div>

<h2>Clock</h2>
<div class="card"><div class="row"><div class="lab">Time zone</div><select id="tz"><option value="ET">Eastern</option><option value="CT">Central</option><option value="MT">Mountain</option><option value="AZ">Arizona</option><option value="PT">Pacific</option></select></div></div>

<h2>Status</h2>
<div class="card" id="kv"></div>

<details id="adm"><summary>Maintenance</summary>
<div class="card" id="lock" style="margin-top:10px"><div class="row col"><div class="lab">Enter the PIN<span class="hint">For updates, Wi-Fi and restarts</span></div><div class="line"><input type="tel" id="pin" inputmode="numeric" autocomplete="off" placeholder="PIN"><button class="sbtn gold" id="unlock">Unlock</button></div></div></div>
<div id="admin" hidden>
<h2>Install firmware from this phone</h2>
<div class="card"><div class="row col">
<label class="file" id="filel"><input type="file" id="fw" accept=".bin,application/octet-stream"><span id="fname">Tap to pick the .bin file</span></label>
<button class="sbtn gold" id="fwgo" style="margin-top:10px">Install</button>
<div class="bar"><i id="bar"></i></div><div class="msg" id="fwmsg"></div></div></div>

<h2>Updates from the internet</h2>
<div class="card">
<div class="row"><div class="lab">Automatic updates<span class="hint">Checks every 6 hours, never during a game</span></div><label class="toggle"><input type="checkbox" id="auto"><i></i></label></div>
<div class="row col"><div class="lab">Update link<span class="hint">Folder holding version.txt and firmware.bin</span></div><div class="line"><input type="url" id="url" autocapitalize="none" autocorrect="off" spellcheck="false"><button class="sbtn" id="urlsave">Save</button></div></div>
<div class="row col"><div class="msg" id="updmsg"></div><div class="line"><button class="sbtn gold" id="check">Check now</button><button class="sbtn" id="install">Reinstall from link</button></div></div>
</div>

<h2>More</h2>
<div class="card">
<div class="row"><div class="lab">Game to replay<span class="hint">MLB game ID, 0 = last Pirates win</span></div><input type="number" id="pk" style="width:130px" inputmode="numeric"></div>
<div class="row"><div class="lab">Change PIN<span class="hint">4 to 8 digits</span></div><div class="line" style="max-width:190px"><input type="tel" id="newpin" inputmode="numeric" autocomplete="off"><button class="sbtn" id="pinsave">Set</button></div></div>
<div class="row"><div class="lab">Wi-Fi setup<span class="hint">Opens PNC-Scoreboard-Setup for 10 min</span></div><button class="sbtn warn" id="wifi">Open</button></div>
<div class="row"><div class="lab">Restart</div><button class="sbtn" id="restart">Restart</button></div>
</div>
</div></details>
</div>
<div class="toast" id="toast"></div>
<script>
const $=q=>document.querySelector(q);let S={},first=true,pin=sessionStorage.getItem('pin')||'';
function toast(t,bad){const e=$('#toast');e.textContent=t;e.className='toast show'+(bad?' bad':'');clearTimeout(e.t);e.t=setTimeout(()=>e.className='toast'+(bad?' bad':''),2400)}
async function post(u,d){const r=await fetch(u,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams(d||{})});const t=await r.text();if(!r.ok)throw new Error(t||('Error '+r.status));return t}
function ago(s){if(s<0)return'not yet';if(s<60)return'just now';if(s<3600)return Math.round(s/60)+' min ago';if(s<86400)return Math.round(s/3600)+' hours ago';return Math.round(s/86400)+' days ago'}
function hr(h){h=+h;return h==0?'Midnight':h<12?h+' AM':h==12?'Noon':(h-12)+' PM'}
function up(s){const d=Math.floor(s/86400),h=Math.floor(s%86400/3600),m=Math.floor(s%3600/60);return d?d+'d '+h+'h':h?h+'h '+m+'m':m+'m'}
function sig(r){return r>-58?'Strong':r>-70?'Good':r>-80?'Weak':'Very weak'}
function esc(s){return String(s).replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]))}
for(const id of['qa','qb']){const s=$('#'+id);if(id=='qa')s.add(new Option('Never',''));for(let h=0;h<24;h++)s.add(new Option(hr(h),h))}
async function load(){try{const r=await fetch('/api/status',{cache:'no-store'});S=await r.json();$('#off').hidden=true;render()}catch(e){$('#off').hidden=false}}
function render(){
const t=$('#tag');t.textContent=S.tag;t.className='tag'+(S.live?' live':'');$('#l1').textContent=S.line1;$('#l2').textContent=S.line2;
$('#dot').className='dot'+(S.err?' red':'');$('#when').textContent=S.err?('Can\u2019t reach MLB right now'):('Scores checked '+ago(S.lastOk));
const rb=$('#replay');rb.querySelector('b').textContent=S.replaying?'Stop the replay':'Replay the last win';rb.querySelector('.i').innerHTML=S.replaying?'&#9632;':'&#9654;';rb.disabled=S.live&&!S.replaying;
$('#lastwin').textContent=S.lastWin?('Replays '+S.lastWin):'';
const kv=[['Wi-Fi',S.wifi+' \u00b7 '+sig(S.rssi)],['Address','http://'+S.host+'<br>http://'+S.ip],['Scores',S.err?esc(S.err):'Checked '+ago(S.lastOk)],['Version',S.fw+' ('+S.fwDate+')'+(S.trial?' \u00b7 checking itself':'')],['Running for',up(S.uptime)]];
$('#kv').innerHTML=kv.map(([a,b])=>'<div class="kv"><span>'+a+'</span><span>'+(a=='Address'?b:esc(b))+'</span></div>').join('');
$('#updmsg').textContent=(S.upd||'')+(S.checked>=0?' \u00b7 checked '+ago(S.checked):'');
if(S.updBusy){$('#bar').style.width=S.updPct+'%'}
if(first){first=false;$('#bright').value=S.bright;$('#brightv').textContent=S.bright+'%';
const q=(S.quiet||'').split('-');$('#qa').value=q.length==2?q[0]:'';$('#qb').value=q.length==2?q[1]:7;$('#qb').disabled=q.length!=2;
const re=$('#replayEvery');if(![...re.options].some(o=>o.value==S.replay))re.add(new Option('Every '+S.replay+' min',S.replay));re.value=S.replay;
$('#tz').value=S.tz;$('#auto').checked=S.auto;$('#url').value=S.url;$('#pk').value=S.replaypk}}
async function save(d,msg){try{await post('/api/settings',Object.assign({save:1},d));if(msg)toast(msg)}catch(e){toast(e.message,1)}}
document.querySelectorAll('[data-do]').forEach(b=>b.onclick=async()=>{try{const t=await post('/api/action',{do:b.dataset.do});toast(t);setTimeout(load,400)}catch(e){toast(e.message,1)}});
let bt;$('#bright').oninput=e=>{$('#brightv').textContent=e.target.value+'%';clearTimeout(bt);bt=setTimeout(()=>post('/api/settings',{bright:e.target.value,save:0}).catch(()=>{}),120)};
$('#bright').onchange=e=>save({bright:e.target.value},'Brightness saved');
function quiet(){const a=$('#qa').value;$('#qb').disabled=a==='';save({quiet:a===''?'':a+'-'+$('#qb').value},a===''?'Night mode off':'Night mode '+hr(a)+' to '+hr($('#qb').value))}
$('#qa').onchange=quiet;$('#qb').onchange=quiet;
$('#replayEvery').onchange=e=>save({replay:e.target.value},'Auto replay saved');
$('#tz').onchange=e=>save({tz:e.target.value},'Time zone saved');
$('#pk').onchange=e=>save({replaypk:e.target.value||0},'Replay game saved');
async function adm(d){return post('/api/admin',Object.assign({pin:pin},d))}
async function unlock(p){try{await post('/api/admin',{pin:p,do:'ping'});pin=p;sessionStorage.setItem('pin',p);$('#lock').hidden=true;$('#admin').hidden=false;return true}catch(e){return e}}
$('#unlock').onclick=async()=>{const r=await unlock($('#pin').value.trim());if(r!==true)toast(r.message,1)};
if(pin)unlock(pin);
$('#fw').onchange=e=>{const f=e.target.files[0];$('#fname').textContent=f?f.name+' \u00b7 '+(f.size/1048576).toFixed(2)+' MB':'Tap to pick the .bin file'};
$('#fwgo').onclick=()=>{const f=$('#fw').files[0];if(!f)return toast('Pick the .bin file first',1);
const x=new XMLHttpRequest();x.open('POST','/update?pin='+encodeURIComponent(pin));$('#fwmsg').textContent='Sending...';
x.upload.onprogress=e=>{if(e.lengthComputable){const p=e.loaded/e.total*100;$('#bar').style.width=p+'%';$('#fwmsg').textContent='Sending '+Math.round(p)+'%'}};
x.onload=()=>{if(x.status==200){toast('Installed! Restarting');waitBack()}else{$('#bar').style.width=0;$('#fwmsg').textContent=x.responseText||'Install failed';toast('Install failed',1)}};
x.onerror=()=>{$('#fwmsg').textContent='Lost the connection while sending. Nothing was changed unless it says installed.';toast('Upload failed',1)};
const fd=new FormData();fd.append('fw',f,f.name);x.send(fd)};
async function waitBack(){$('#fwmsg').textContent='Restarting... this page reconnects by itself';await new Promise(r=>setTimeout(r,6000));
for(let i=0;i<60;i++){try{const r=await fetch('/api/status',{cache:'no-store'});if(r.ok){S=await r.json();render();$('#bar').style.width='100%';$('#fwmsg').textContent='Back up on version '+S.fw+(S.trial?'. It checks itself for about a minute, then keeps the new version.':'.');return}}catch(e){}await new Promise(r=>setTimeout(r,2000))}
$('#fwmsg').textContent='Not back yet. Give it a minute, then reload this page.'}
$('#check').onclick=async()=>{try{toast(await adm({do:'check'}));setTimeout(load,4000)}catch(e){toast(e.message,1)}};
$('#install').onclick=async()=>{if(!confirm('Download firmware.bin from the update link and install it now, even if it is the same version?'))return;try{toast(await adm({do:'install'}));setTimeout(load,3000)}catch(e){toast(e.message,1)}};
$('#auto').onchange=async e=>{try{toast(await adm({do:'auto',v:e.target.checked?1:0}))}catch(x){toast(x.message,1)}};
$('#urlsave').onclick=async()=>{try{toast(await adm({do:'url',v:$('#url').value.trim()}))}catch(e){toast(e.message,1)}};
$('#pinsave').onclick=async()=>{const n=$('#newpin').value.trim();try{toast(await adm({do:'setpin',v:n}));pin=n;sessionStorage.setItem('pin',n);$('#newpin').value=''}catch(e){toast(e.message,1)}};
$('#wifi').onclick=async()=>{if(!confirm('Open Wi-Fi setup? The scoreboard leaves your Wi-Fi and shows a QR code. Join PNC-Scoreboard-Setup to pick a network. If nobody does, it goes back to the saved Wi-Fi in 10 minutes.'))return;try{toast(await adm({do:'wifisetup'}))}catch(e){toast(e.message,1)}};
$('#restart').onclick=async()=>{if(!confirm('Restart the scoreboard?'))return;try{toast(await adm({do:'restart'}));setTimeout(()=>{first=true},5000)}catch(e){toast(e.message,1)}};
load();setInterval(()=>{if(!document.hidden)load()},4000);
</script></body></html>
)PNCPAGE";

const char ICON_SVG[] PROGMEM = R"PNCSVG(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><rect width="64" height="64" rx="14" fill="#FDB827"/><text x="32" y="47" font-family="Georgia,serif" font-weight="900" font-size="42" text-anchor="middle">P</text></svg>)PNCSVG";

// 180x180 home-screen icon (gold square, black P)
const uint8_t ICON_PNG[] = {
  0x89,0x50,0x4e,0x47,0x0d,0x0a,0x1a,0x0a,0x00,0x00,0x00,0x0d,0x49,0x48,0x44,0x52,0x00,0x00,0x00,0xb4,
  0x00,0x00,0x00,0xb4,0x04,0x03,0x00,0x00,0x00,0xcf,0xe3,0x1b,0x01,0x00,0x00,0x00,0x30,0x50,0x4c,0x54,
  0x45,0xfd,0xb8,0x27,0xf7,0xb4,0x26,0xe0,0xa3,0x23,0xbf,0x8b,0x1d,0x98,0x6e,0x17,0x86,0x61,0x15,0x82,
  0x5f,0x14,0x74,0x55,0x12,0x64,0x49,0x0f,0x54,0x3d,0x0d,0x46,0x33,0x0b,0x3d,0x2c,0x09,0x1a,0x12,0x04,
  0x0d,0x09,0x02,0x04,0x03,0x01,0x00,0x00,0x00,0x7f,0x72,0x3c,0x2e,0x00,0x00,0x01,0xb8,0x49,0x44,0x41,
  0x54,0x78,0xda,0xed,0x99,0x3d,0x4b,0xc3,0x50,0x14,0x86,0x93,0x98,0x3a,0x97,0xfa,0x07,0xaa,0xf8,0x01,
  0x4e,0x71,0x51,0xaa,0x8b,0x7f,0x40,0xe9,0xe0,0x5c,0x3b,0xb8,0x3a,0x89,0x93,0x83,0xc5,0xcd,0x4d,0x04,
  0x27,0x11,0x14,0x57,0x91,0xea,0x2f,0xe8,0xd6,0xe2,0x07,0x74,0x72,0x53,0x33,0x89,0xe0,0x57,0xe7,0xb4,
  0xcd,0x71,0xf4,0x0c,0xa6,0xa6,0xc9,0x7b,0x8b,0xca,0xfb,0x4c,0xe7,0x10,0xf2,0xa4,0x39,0xbd,0xf7,0xdc,
  0x7b,0x5b,0xcb,0x22,0x84,0x10,0x42,0x08,0x21,0x84,0x10,0x42,0x08,0x21,0xbf,0x1f,0x3b,0xf2,0x4a,0x26,
  0x88,0xb8,0x20,0x0f,0x1f,0x37,0x67,0xb7,0xad,0x14,0x0f,0xcd,0x48,0x2f,0x5e,0x36,0x8c,0xa9,0x45,0xea,
  0x9e,0x31,0xb5,0x04,0x9e,0x31,0xb5,0x04,0xf9,0x9e,0x02,0x27,0x4d,0xc9,0xea,0x59,0x53,0x9f,0x5a,0xe4,
  0x32,0xcd,0xe0,0x5c,0xfd,0xf2,0x1c,0x5b,0x96,0x9d,0x9b,0x3d,0xd7,0xea,0x8e,0x07,0x2b,0x88,0xbc,0x5f,
  0xad,0xac,0xab,0x7c,0xe8,0x14,0x59,0xeb,0xf0,0x60,0x4f,0x65,0xd3,0x1e,0xf2,0x6b,0x94,0x4d,0x5f,0xdd,
  0xbe,0x0f,0x1d,0x21,0x9d,0x92,0x4a,0x0a,0xd8,0xc1,0x57,0x57,0xb1,0x5b,0x84,0xaa,0x3b,0x15,0x95,0xec,
  0x60,0xa7,0xcc,0x91,0x8a,0x27,0xb0,0xea,0x67,0x15,0x0f,0x67,0xa1,0xea,0x6e,0x53,0x09,0x3c,0xa8,0x5a,
  0xaa,0x2a,0x29,0x63,0xdb,0x53,0x4d,0xc5,0x33,0x58,0xf5,0xa3,0x8a,0xc7,0xb0,0xea,0xb7,0x38,0xab,0x6b,
  0x32,0x75,0x57,0xb7,0x28,0xac,0x5a,0xe2,0x18,0x92,0xa9,0x43,0x73,0x05,0x11,0x73,0xea,0x58,0x24,0x53,
  0xdb,0x11,0x6f,0x00,0x50,0x3b,0x83,0x51,0x87,0xe6,0xd4,0x5d,0xac,0x7a,0xc4,0x5c,0x41,0x46,0x55,0x7c,
  0x8f,0x55,0x17,0x23,0xba,0x60,0x7a,0xb5,0xad,0xd5,0x55,0xa8,0xda,0xcd,0x7f,0xbf,0xe2,0x00,0xd4,0x53,
  0x2a,0x0e,0x5a,0x50,0xb5,0x3e,0x6c,0x5c,0x43,0x27,0xba,0xab,0x97,0xc3,0x6d,0xa8,0x7a,0x5e,0xc5,0xed,
  0x1a,0x52,0xed,0x5e,0xa8,0xa4,0x81,0xec,0x7c,0xce,0xa1,0xda,0xd4,0x84,0x25,0xa0,0xda,0xd9,0xd2,0x95,
  0xbe,0xf3,0x7b,0xbc,0x5d,0x7f,0xe2,0xdc,0xf8,0xee,0xa2,0x6e,0x4d,0x4b,0x98,0xb3,0x4c,0xbf,0xc7,0xa4,
  0x54,0x0b,0xd8,0xd3,0xb2,0x29,0x75,0xb0,0x60,0xea,0x48,0xda,0x9e,0xf3,0x0d,0xa9,0x1b,0x93,0x4d,0xcb,
  0x88,0xfa,0x75,0xad,0xe0,0xff,0x34,0xb5,0x12,0xec,0x6f,0x62,0xfe,0xd4,0xd2,0x87,0xfa,0xa4,0x3c,0x88,
  0x2d,0x0e,0xd5,0x54,0x53,0x4d,0x35,0xd5,0x54,0x53,0x4d,0x35,0xd5,0x7f,0x49,0x1d,0x4d,0xd4,0x5f,0x3e,
  0x15,0xd6,0x9a,0x6a,0x42,0x08,0x21,0x84,0x10,0x42,0x08,0x21,0x84,0xfc,0x27,0x3e,0x01,0x8a,0xf4,0x3e,
  0xdb,0x32,0x09,0xf5,0xfd,0x00,0x00,0x00,0x00,0x49,0x45,0x4e,0x44,0xae,0x42,0x60,0x82,
};
