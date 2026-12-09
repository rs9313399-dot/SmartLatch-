#pragma once
#include <pgmspace.h>

const char INDEX_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Smart Access</title>
<style>
:root{--bg:#f3f3ef;--fg:#111;--mut:#6b6b64;--card:#fff;--ok:#0a7d3b;--bad:#c4260f;--warn:#a85f00}
@media(prefers-color-scheme:dark){:root{--bg:#0f100f;--fg:#f1f1ec;--mut:#9a9a92;--card:#181918;--ok:#3ecf7a;--bad:#ff6b57;--warn:#f0a030}}
*{box-sizing:border-box}[hidden]{display:none!important}
body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.45 system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
header{display:flex;justify-content:space-between;align-items:center;padding:14px 16px;border-bottom:3px solid var(--fg)}
h1{margin:0;font-size:18px;letter-spacing:.08em;text-transform:uppercase}
.pill{font:700 12px monospace;padding:3px 8px;border:2px solid var(--fg)}
.pill.bad{color:var(--bad);border-color:var(--bad)}
nav{display:flex;gap:0;overflow-x:auto;border-bottom:2px solid var(--fg)}
nav button{flex:0 0 auto;background:none;border:0;border-right:1px solid var(--mut);padding:11px 14px;color:var(--fg);font:600 13px inherit;cursor:pointer;text-transform:uppercase;letter-spacing:.05em}
nav button.on{background:var(--fg);color:var(--bg)}
main{max-width:880px;margin:0 auto;padding:16px}
.card{background:var(--card);border:2px solid var(--fg);padding:16px;margin-bottom:16px}
.card h2{margin:0 0 12px;font-size:14px;text-transform:uppercase;letter-spacing:.08em}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(200px,1fr));gap:12px}
.tile{border:2px solid var(--fg);padding:10px}.tile small{display:block;color:var(--mut);text-transform:uppercase;font-size:11px;letter-spacing:.06em}
.tile b{font-size:17px;word-break:break-word}
label{display:block;margin:10px 0 4px;font-size:12px;text-transform:uppercase;letter-spacing:.05em;color:var(--mut)}
input,select{width:100%;padding:10px;border:2px solid var(--fg);background:var(--bg);color:var(--fg);font:inherit;border-radius:0}
.row{display:flex;gap:8px;flex-wrap:wrap;margin-top:12px}
button.b{padding:10px 16px;border:2px solid var(--fg);background:var(--fg);color:var(--bg);font:700 13px inherit;text-transform:uppercase;letter-spacing:.05em;cursor:pointer}
button.b.o{background:none;color:var(--fg)}button.b.d{background:var(--bad);border-color:var(--bad);color:#fff}
.mut{color:var(--mut);font-size:13px}.big{font:700 34px monospace;letter-spacing:.2em;text-align:center;padding:14px;border:2px dashed var(--fg);margin-top:12px}
.keys{display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:8px}
.key{border:2px solid var(--fg);padding:8px}.key.learn{background:var(--warn);color:#000}
.key code{display:block;font-size:12px;min-height:18px;margin:4px 0}
table{width:100%;border-collapse:collapse}td{padding:8px;border-bottom:1px solid var(--mut);font-size:13px}td:first-child{color:var(--mut);white-space:nowrap;width:1%}
#toast{position:fixed;left:50%;bottom:20px;transform:translateX(-50%);background:var(--fg);color:var(--bg);padding:10px 16px;font-weight:600;opacity:0;pointer-events:none;transition:opacity .2s;max-width:90%}
#toast.show{opacity:1}#toast.bad{background:var(--bad);color:#fff}
.wrap{max-width:420px;margin:8vh auto;padding:16px}
</style></head><body>

<div id="auth" class="wrap" hidden>
 <div class="card"><h2 id="aTitle">Admin login</h2>
  <div id="loginF"><label>Master password</label><input id="l1" type="password" autocomplete="current-password">
   <div class="row"><button class="b" onclick="doLogin()">Login</button></div></div>
  <div id="setupF" hidden>
   <p class="mut">First-time setup. Set a master password (admin) and a NEW access password (digits only, used on the IR remote). The default 123456 is not accepted.</p>
   <label>Master password (8-32 chars)</label><input id="s1" type="password" autocomplete="new-password">
   <label>Confirm master password</label><input id="s2" type="password" autocomplete="new-password">
   <label>New access password (4-8 digits)</label><input id="s3" type="password" inputmode="numeric" autocomplete="off">
   <label>Confirm access password</label><input id="s4" type="password" inputmode="numeric" autocomplete="off">
   <div class="row"><button class="b" onclick="doSetup()">Save &amp; continue</button></div></div>
 </div></div>

<div id="app" hidden>
<header><h1>Smart Access</h1><span id="pill" class="pill">...</span></header>
<nav id="nav"></nav>
<main>

<section id="t_overview">
 <div class="grid" id="ovg"></div>
</section>

<section id="t_access" hidden><div class="card"><h2>Change access password</h2>
 <p class="mut">Used on the IR remote. Digits only. The length of the new password becomes the required length. Master password is required every time.</p>
 <label>New access password (4-8 digits)</label><input id="a1" type="password" inputmode="numeric" autocomplete="off">
 <label>Confirm new access password</label><input id="a2" type="password" inputmode="numeric" autocomplete="off">
 <label>Master password</label><input id="a3" type="password" autocomplete="current-password">
 <div class="row"><button class="b" onclick="chgAcc()">Update access password</button></div></div></section>

<section id="t_otp" hidden>
 <div class="card"><h2>One-time password</h2>
  <div class="grid">
   <div class="tile"><small>Status</small><b id="x_st">-</b></div>
   <div class="tile"><small>Created</small><b id="x_cr">-</b></div>
   <div class="tile"><small>Expires</small><b id="x_ex">-</b></div>
   <div class="tile"><small>Remaining</small><b id="x_rm">-</b></div>
   <div class="tile"><small>Uses</small><b id="x_us">-</b></div></div>
  <div id="otpBox" class="big" hidden></div>
  <p class="mut" id="otpNote" hidden>Shown once. The device keeps only a salted hash, in RAM. Enter it on the IR remote then press Enter.</p>
  <div class="row"><button class="b" onclick="genOtp()">Generate OTP</button><button class="b d" onclick="revOtp()">Revoke OTP</button></div></div>
 <div class="card"><h2>OTP settings (apply to next OTP)</h2>
  <label>OTP length (4-8 digits)</label><input id="o_len" type="number" min="4" max="8">
  <label>Validity</label><div class="row" style="margin:0"><input id="o_val" type="number" min="1" style="flex:2"><select id="o_unit" style="flex:1"><option value="60">minutes</option><option value="1">seconds</option></select></div>
  <label>Max successful uses (1 = single-use)</label><input id="o_max" type="number" min="1" max="10">
  <div class="row"><button class="b" onclick="saveOtp()">Save OTP settings</button></div></div>
</section>

<section id="t_ir" hidden>
 <div class="card"><h2>Remote buttons</h2>
  <p class="mut">Click Learn, then press the remote button you want. Codes are saved on the device. Different remotes use different codes.</p>
  <div class="keys" id="keys"></div></div>
 <div class="card"><h2>Live receiver / test</h2>
  <div class="grid"><div class="tile"><small>Last code</small><b id="ir_last">-</b></div><div class="tile"><small>Mapped to</small><b id="ir_fn">-</b></div></div>
  <div class="row"><button class="b o" id="testBtn" onclick="toggleTest()">Start test mode</button></div>
  <p class="mut">Test mode (60 s) shows pressed codes without entering anything into the password buffer.</p></div>
</section>

<section id="t_lock" hidden><div class="card"><h2>Lock configuration</h2>
 <label>Mechanism</label><select id="k_type"><option value="0">Servo motor</option><option value="1">Solenoid lock</option></select>
 <label>Servo locked angle (0-180)</label><input id="k_sl" type="number" min="0" max="180">
 <label>Servo unlocked angle (0-180)</label><input id="k_su" type="number" min="0" max="180">
 <label>Automatic relock</label><select id="k_ar"><option value="1">Enabled</option><option value="0">Disabled (servo only, relock manually)</option></select>
 <p class="mut">Solenoid always relocks automatically so the coil can't overheat.</p>
 <div class="row"><button class="b" onclick="saveLock()">Save</button><button class="b o" onclick="lockAct('test')">Test unlock</button><button class="b o" onclick="lockAct('close')">Lock now</button></div></div></section>

<section id="t_time" hidden><div class="card"><h2>Timing</h2>
 <label>Door unlock duration - servo (seconds)</label><input id="m_u" type="number" min="1" max="3600">
 <label>Solenoid activation duration (seconds, max 60)</label><input id="m_s" type="number" min="1" max="60">
 <div class="row"><button class="b" onclick="saveTime()">Save timing</button></div>
 <p class="mut" id="m_sum"></p>
 <p class="mut">OTP validity and usage limit are set in the OTP tab. Door unlock duration and OTP validity are independent.</p></div></section>

<section id="t_dev" hidden>
 <div class="card"><h2>Wi-Fi access point</h2>
  <label>SSID</label><input id="w_s" maxlength="32">
  <label>Wi-Fi password (empty = open, otherwise 8-32)</label><input id="w_p" type="password" maxlength="32" autocomplete="new-password">
  <label>Master password</label><input id="w_m" type="password" autocomplete="current-password">
  <div class="row"><button class="b" onclick="saveWifi()">Save (applies after restart)</button></div></div>
 <div class="card"><h2>Master password</h2>
  <label>Current master password</label><input id="p_o" type="password" autocomplete="current-password">
  <label>New master password (8-32)</label><input id="p_n" type="password" autocomplete="new-password">
  <div class="row"><button class="b" onclick="chgMaster()">Change master password</button></div></div>
 <div class="card"><h2>Device</h2><div class="row" style="margin-top:0">
  <button class="b o" onclick="restart()">Restart device</button><button class="b o" onclick="logout()">Logout</button></div>
  <label>Reset configuration (needs master password)</label><input id="r_m" type="password" autocomplete="current-password">
  <div class="row"><button class="b d" onclick="factory()">Factory reset</button></div></div>
</section>

<section id="t_logs" hidden><div class="card"><h2>Activity log (newest first)</h2>
 <p class="mut">Kept in RAM (last 32 events), cleared on restart. Passwords and OTPs are never logged.</p>
 <table id="logT"></table><div class="row"><button class="b o" onclick="loadLogs()">Refresh</button></div></div></section>

</main></div>
<div id="toast"></div>

<script>
const $=i=>document.getElementById(i);
const TABS=[['overview','Overview'],['access','Access'],['otp','OTP'],['ir','IR Remote'],['lock','Lock'],['time','Timing'],['dev','Device'],['logs','Logs']];
const KN=['0','1','2','3','4','5','6','7','8','9','Enter / OK','Clear / Backspace','Cancel'];
const OV=[['dev','Device'],['wifi','Wi-Fi'],['lock','Lock status'],['mech','Mechanism'],['otp','OTP'],['last','Last access attempt'],['rem','Unlock remaining'],['mem','Free memory']];
let T=sessionStorage.getItem('t')||'',poll=0,prevL=-1,cur='overview',testOn=false,setupMode=false,C={};
const dur=s=>{s=Math.max(0,s|0);const h=s/3600|0,m=s%3600/60|0,x=s%60;return(h?h+'h ':'')+(h||m?m+'m ':'')+x+'s'};
function toast(m,b){const t=$('toast');t.textContent=m;t.className=b?'show bad':'show';clearTimeout(t._h);t._h=setTimeout(()=>t.className='',2800)}
async function api(p,d){
 const o={headers:{'X-Token':T}};if(d){o.method='POST';o.body=new URLSearchParams(d)}
 let r;try{r=await fetch(p,o)}catch(e){$('pill').textContent='OFFLINE';$('pill').className='pill bad';throw e}
 if(r.status==401){showAuth();throw 'auth'}
 const j=await r.json();if(j.ok===false&&j.err)toast(j.err,1);return j}
async function showAuth(){
 clearInterval(poll);$('app').hidden=true;$('auth').hidden=false;
 const s=await (await fetch('/api/state')).json();setupMode=!s.configured;
 $('aTitle').textContent=setupMode?'First-time setup':'Admin login';$('setupF').hidden=!setupMode;$('loginF').hidden=setupMode}
function enter(j){T=j.token;sessionStorage.setItem('t',T);$('auth').hidden=true;$('app').hidden=false;
 ['l1','s1','s2','s3','s4'].forEach(i=>$(i).value='');tab('overview');loadCfg();tick();clearInterval(poll);poll=setInterval(tick,1000)}
async function doLogin(){const j=await api('/api/login',{mpw:$('l1').value});if(j.ok)enter(j)}
async function doSetup(){
 if($('s1').value!==$('s2').value)return toast('Master passwords do not match',1);
 if($('s3').value!==$('s4').value)return toast('Access passwords do not match',1);
 const j=await api('/api/setup',{mpw:$('s1').value,apw:$('s3').value});if(j.ok)enter(j)}
async function logout(){try{await api('/api/logout',{})}catch(e){}T='';sessionStorage.removeItem('t');showAuth()}

function buildUI(){
 $('nav').innerHTML=TABS.map(t=>`<button id="n_${t[0]}" onclick="tab('${t[0]}')">${t[1]}</button>`).join('');
 $('ovg').innerHTML=OV.map(o=>`<div class="tile"><small>${o[1]}</small><b id="o_${o[0]}">-</b></div>`).join('');
 $('keys').innerHTML=KN.map((n,i)=>`<div class="key" id="key${i}"><b>${n}</b><code id="c${i}"></code><button class="b o" onclick="learn(${i})">Learn</button></div>`).join('')}
function tab(n){cur=n;TABS.forEach(t=>{$('t_'+t[0]).hidden=t[0]!=n;$('n_'+t[0]).className=t[0]==n?'on':''});
 if(n=='logs')loadLogs();if(n!='overview'&&n!='logs')loadCfg()}
async function loadCfg(){const c=await api('/api/cfg');if(!c.ok)return;C=c;
 $('k_type').value=c.lockType;$('k_sl').value=c.servoLocked;$('k_su').value=c.servoUnlocked;$('k_ar').value=c.autoRelock;
 $('m_u').value=c.unlockSec;$('m_s').value=c.solSec;$('o_len').value=c.otpLen;$('o_max').value=c.otpMax;
 if(c.otpValidSec%60==0){$('o_val').value=c.otpValidSec/60;$('o_unit').value=60}else{$('o_val').value=c.otpValidSec;$('o_unit').value=1}
 $('w_s').value=c.ssid;c.codes.forEach((x,i)=>$('c'+i).textContent=x||'not set');
 $('m_sum').textContent='Current: OTP valid '+dur(c.otpValidSec)+', '+c.otpMax+' use(s). Door unlock '+dur(c.lockType?c.solSec:c.unlockSec)+'.'}
async function tick(){
 let s;try{s=await api('/api/status')}catch(e){return}
 $('pill').textContent='ONLINE';$('pill').className='pill';
 const set=(i,v)=>{$('o_'+i).textContent=v};
 set('dev','Online - up '+dur(s.up));set('wifi',s.ssid+' - '+s.clients+' client(s) - '+s.ip);
 set('lock',s.lock);set('mech',s.type?'Solenoid':'Servo');
 set('otp',s.otp+(s.otp=='Active'?' - '+dur(s.otpRem)+' left - '+s.otpUses+'/'+s.otpMax+' used':''));
 set('last',s.last?s.last+' - '+dur(s.lastAge)+' ago':'None yet');
 set('rem',s.lock=='UNLOCKED'?(s.rem<0?'Manual lock':dur(s.rem)):'-');set('mem',(s.heap/1024).toFixed(1)+' KB');
 $('x_st').textContent=s.otp;
 if(s.otp=='Active'||s.otp=='Used'||s.otp=='Expired'||s.otp=='Revoked'){
  $('x_cr').textContent=new Date(Date.now()-s.otpAge*1000).toLocaleTimeString();
  $('x_ex').textContent=new Date(Date.now()-s.otpAge*1000+s.otpValid*1000).toLocaleTimeString();
  $('x_rm').textContent=s.otp=='Active'?dur(s.otpRem):'-';$('x_us').textContent=s.otpUses+' / '+s.otpMax}
 else{['x_cr','x_ex','x_rm','x_us'].forEach(i=>$(i).textContent='-')}
 if(s.otp!='Active'){$('otpBox').hidden=true;$('otpNote').hidden=true}
 $('ir_last').textContent=s.irLast?s.irLast+' ('+dur(s.irLastAge)+' ago)':'-';$('ir_fn').textContent=s.irFn;
 testOn=!!s.test;$('testBtn').textContent=testOn?'Stop test mode':'Start test mode';
 for(let i=0;i<13;i++)$('key'+i).className='key'+(s.learn==i?' learn':'');
 if(prevL>=0&&s.learn<0){loadCfg();toast('Button saved')}prevL=s.learn}
async function genOtp(){const j=await api('/api/otp/gen',{});if(j.ok){$('otpBox').textContent=j.otp;$('otpBox').hidden=false;$('otpNote').hidden=false;tick()}}
async function revOtp(){const j=await api('/api/otp/revoke',{});if(j.ok){toast('OTP revoked');tick()}}
async function saveOtp(){const v=$('o_val').value*$('o_unit').value;
 const j=await api('/api/cfg',{otpLen:$('o_len').value,otpValidSec:v,otpMax:$('o_max').value});if(j.ok){toast('OTP settings saved');loadCfg()}}
async function chgAcc(){if($('a1').value!==$('a2').value)return toast('Passwords do not match',1);
 const j=await api('/api/pass/access',{apw:$('a1').value,mpw:$('a3').value});if(j.ok){toast('Access password updated');['a1','a2','a3'].forEach(i=>$(i).value='')}}
async function learn(i){const j=await api('/api/ir/learn',{k:i});if(j.ok)toast('Press the remote button now')}
async function toggleTest(){await api('/api/ir/test',{on:testOn?0:1});tick()}
async function saveLock(){const j=await api('/api/cfg',{lockType:$('k_type').value,servoLocked:$('k_sl').value,servoUnlocked:$('k_su').value,autoRelock:$('k_ar').value});if(j.ok){toast('Saved');loadCfg()}}
async function lockAct(a){const j=await api('/api/lock',{action:a});if(j.ok)toast(a=='close'?'Locking':'Unlocking')}
async function saveTime(){const j=await api('/api/cfg',{unlockSec:$('m_u').value,solSec:$('m_s').value});if(j.ok){toast('Timing saved');loadCfg()}}
async function saveWifi(){const j=await api('/api/wifi',{ssid:$('w_s').value,wpass:$('w_p').value,mpw:$('w_m').value});if(j.ok){toast('Saved. Restart to apply');$('w_m').value='';$('w_p').value=''}}
async function chgMaster(){const j=await api('/api/pass/master',{mpw:$('p_o').value,npw:$('p_n').value});if(j.ok){toast('Master password changed');T='';sessionStorage.removeItem('t');showAuth()}}
async function restart(){await api('/api/restart',{});toast('Restarting... reconnect in a few seconds')}
async function factory(){if(!confirm('Erase ALL settings and passwords?'))return;const j=await api('/api/reset',{mpw:$('r_m').value});if(j.ok){toast('Resetting...');T='';sessionStorage.removeItem('t')}}
async function loadLogs(){const j=await api('/api/logs');if(!j.ok)return;
 $('logT').innerHTML=j.logs.map(l=>{const a=j.up-l.t;return`<tr><td>${dur(a)} ago</td><td></td></tr>`}).join('');
 const rows=$('logT').rows;j.logs.forEach((l,i)=>rows[i].cells[1].textContent=l.e);
 if(!j.logs.length)$('logT').innerHTML='<tr><td>No events</td></tr>'}
buildUI();
fetch('/api/state',{headers:{'X-Token':T}}).then(r=>r.json()).then(s=>{if(s.configured&&s.auth&&T){enter({token:T})}else showAuth()}).catch(showAuth);
</script></body></html>)HTML";
