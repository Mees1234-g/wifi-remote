#pragma once
// De webinterface: één pagina, gegevens komen via /api/... als JSON.
#include <Arduino.h>

static const char PAGE_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="nl"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Wifi-afstandsbediening</title>
<style>
:root{--bg:#f3f4f6;--card:#fff;--ink:#1c2330;--mut:#687282;--acc:#0b6bcb;--ok:#1b8a4b;--bad:#c23b2e;--line:#e1e4e9}
@media(prefers-color-scheme:dark){:root{--bg:#121519;--card:#1b1f26;--ink:#e7e9ed;--mut:#99a1ad;--acc:#58a6ff;--ok:#3fb96f;--bad:#f06a5d;--line:#2b3039}}
*{box-sizing:border-box}
body{margin:0;font:15px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif;background:var(--bg);color:var(--ink)}
main{max-width:520px;margin:0 auto;padding:18px 14px 40px}
h1{font-size:21px;margin:6px 0 2px}
.sub{color:var(--mut);margin:0 0 16px;font-size:13px}
section{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:14px 16px;margin-bottom:14px}
h2{font-size:15px;margin:0 0 10px}
.row{display:flex;justify-content:space-between;gap:12px;padding:6px 0;border-bottom:1px solid var(--line);font-size:14px}
.row:last-child{border:0}
.row>span:first-child{color:var(--mut);white-space:nowrap}
.row>span:last-child{text-align:right;word-break:break-word}
.dot{display:inline-block;width:8px;height:8px;border-radius:50%;margin-right:6px;background:var(--mut);vertical-align:1px}
.on{background:var(--ok)}.off{background:var(--bad)}
label{display:block;font-size:13px;color:var(--mut);margin:12px 0 4px}
input{width:100%;padding:9px 10px;border:1px solid var(--line);border-radius:8px;background:var(--bg);color:var(--ink);font:inherit}
input:focus{outline:2px solid var(--acc);outline-offset:-1px}
.grid{display:grid;grid-template-columns:1fr 92px;gap:10px}
button{font:inherit;border:0;border-radius:8px;padding:10px 14px;background:var(--acc);color:#fff;cursor:pointer}
button:disabled{opacity:.6}
button.sec{background:transparent;color:var(--acc);border:1px solid var(--line)}
button.danger{background:transparent;color:var(--bad);border:1px solid var(--line)}
.nets{margin-top:10px;max-height:200px;overflow:auto;border:1px solid var(--line);border-radius:8px;display:none}
.nets div{padding:9px 10px;border-bottom:1px solid var(--line);cursor:pointer;display:flex;justify-content:space-between;gap:10px}
.nets div:last-child{border:0}
.nets div:hover{background:var(--bg)}
.nets span:last-child{color:var(--mut);font-size:13px;white-space:nowrap}
.hint{font-size:12.5px;color:var(--mut);margin:6px 0 0}
.actions{display:flex;gap:8px;flex-wrap:wrap;margin-top:14px}
#msg{padding:10px 12px;border-radius:8px;margin-bottom:14px;display:none;background:var(--card);border:1px solid var(--acc)}
</style></head><body><main>
<h1 id="title">Wifi-afstandsbediening</h1>
<p class="sub" id="fw">&nbsp;</p>
<div id="msg"></div>

<section><h2>Status</h2>
<div class="row"><span>Wifi</span><span id="s_wifi">…</span></div>
<div class="row"><span>IP-adres</span><span id="s_ip">…</span></div>
<div class="row"><span>Home Assistant</span><span id="s_mqtt">…</span></div>
<div class="row"><span>Accu</span><span id="s_bat">…</span></div>
<div class="row"><span>Laatste knop</span><span id="s_key">…</span></div>
</section>

<form id="f" autocomplete="off">
<section><h2>Wifi</h2>
<button type="button" class="sec" id="scan">Netwerken zoeken</button>
<div class="nets" id="nets"></div>
<label for="ssid">Netwerknaam (SSID)</label>
<input id="ssid" name="ssid" maxlength="32" autocapitalize="none">
<label for="pass">Wachtwoord</label>
<input id="pass" name="pass" type="password" maxlength="64" autocomplete="new-password">
<p class="hint" id="pass_hint">Alleen 2,4 GHz-netwerken werken.</p>
</section>

<section><h2>Home Assistant (MQTT)</h2>
<p class="hint" style="margin:0 0 4px">Gebruik de MQTT-broker van Home Assistant (de Mosquitto-add-on). Na het opslaan verschijnt de afstandsbediening vanzelf onder Instellingen → Apparaten → MQTT.</p>
<div class="grid">
<div><label for="mhost">Broker (IP-adres of naam)</label><input id="mhost" name="mhost" placeholder="bv. 192.168.1.10" autocapitalize="none"></div>
<div><label for="mport">Poort</label><input id="mport" name="mport" type="number" min="1" max="65535" value="1883"></div>
</div>
<label for="muser">Gebruikersnaam</label>
<input id="muser" name="muser" autocapitalize="none">
<label for="mpass">Wachtwoord</label>
<input id="mpass" name="mpass" type="password" autocomplete="new-password">
<p class="hint" id="mpass_hint"></p>
<label for="name">Apparaatnaam</label>
<input id="name" name="name" maxlength="40">
<p class="hint">Zo heet hij in Home Assistant en op je netwerk.</p>
</section>
<div class="actions"><button type="submit" id="save">Opslaan en herstarten</button></div>
</form>

<section><h2>Apparaten</h2>
<p class="hint" style="margin:0 0 8px">Tot 8 lampen of schakelaars. Makkelijker: kies ze in Home Assistant bij Wifi Remote. Gebruik de entity_id uit Home Assistant (bv. <code>light.woonkamer</code>).</p>
<div id="devlist"></div>
<div class="actions" style="margin-top:8px">
<button type="button" class="sec" id="devadd">+ Apparaat</button>
<button type="button" id="devsave">Opslaan</button>
</div>
<h2 style="margin-top:16px">Favorieten (F1–F4)</h2>
<p class="hint" style="margin:0 0 8px">Wijs een apparaat toe aan de sneltoetsen F1 t/m F4.</p>
<div id="favs"></div>
</section>

<section style="margin-top:14px"><h2>Onderhoud</h2>
<form method="POST" action="/update" enctype="multipart/form-data" id="upf">
<label for="fwfile">Nieuwe firmware (.bin). Vraagt hij om inloggen: gebruiker admin, wachtwoord is de webcode op het scherm.</label>
<input type="file" id="fwfile" name="firmware" accept=".bin">
<div class="actions">
<button type="submit" class="sec" id="upbtn">Firmware bijwerken</button>
<button type="button" class="danger" id="reset">Fabrieksinstellingen</button>
</div></form>
</section>
</main>
<script>
let act=Date.now();['pointerdown','keydown','input'].forEach(e=>addEventListener(e,()=>act=Date.now()));
const XR={'X-Remote':'1'};
const $=id=>document.getElementById(id);
const esc=s=>String(s??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const dot=(on,t)=>'<span class="dot '+(on?'on':'off')+'"></span>'+t;
function msg(t){const m=$('msg');m.textContent=t;m.style.display='block';window.scrollTo(0,0)}
async function status(){
 try{
  const s=await (await fetch('/api/status'+(Date.now()-act<60000?'?active=1':''))).json();
  $('s_wifi').innerHTML=s.wifi.connected?dot(1,esc(s.wifi.ssid)+' ('+s.wifi.rssi+' dBm)'):dot(0,s.wifi.ssid?'verbinden met '+esc(s.wifi.ssid)+'…':'niet ingesteld');
  $('s_ip').textContent=(s.wifi.ip||'–')+(s.ap.active?' · setup-netwerk: '+s.ap.ssid:'');
  $('s_mqtt').innerHTML=dot(s.mqtt.connected,esc(s.mqtt.text));
  $('s_bat').textContent=s.battery.v.toFixed(2)+' V ('+s.battery.pct+' %)';
  $('s_key').textContent=s.lastKey||'–';
  $('fw').textContent=s.id+' · firmware '+s.fw+(s.wifi.host?' · '+s.wifi.host+'.local':'');
 }catch(e){}
}
async function load(){
 try{
  const c=await (await fetch('/api/config')).json();
  for(const k of ['ssid','mhost','mport','muser','name'])$(k).value=c[k]??'';
  $('title').textContent=c.name;document.title=c.name;
  if(c.hasPass){$('pass').placeholder='(ongewijzigd)';$('pass_hint').textContent='Leeg laten = opgeslagen wachtwoord houden. Alleen 2,4 GHz-netwerken werken.'}
  if(c.hasMpass){$('mpass').placeholder='(ongewijzigd)';$('mpass_hint').textContent='Leeg laten = opgeslagen wachtwoord houden.'}
 }catch(e){msg('Kan instellingen niet laden.')}
}
$('scan').onclick=async()=>{
 const b=$('scan'),n=$('nets');b.disabled=true;b.textContent='Zoeken…';
 try{
  const l=await (await fetch('/api/scan')).json();
  n.innerHTML='';
  if(!l.length)n.innerHTML='<div>Geen netwerken gevonden</div>';
  l.forEach(x=>{const d=document.createElement('div');
   d.innerHTML='<span>'+esc(x.ssid)+(x.secure?' 🔒':'')+'</span><span>'+x.rssi+' dBm</span>';
   d.onclick=()=>{$('ssid').value=x.ssid;$('pass').value='';$('pass').focus()};n.appendChild(d)});
  n.style.display='block';
 }catch(e){msg('Zoeken mislukt, probeer het nog eens.')}
 b.disabled=false;b.textContent='Opnieuw zoeken';
};
$('f').onsubmit=async e=>{
 e.preventDefault();
 if(!$('ssid').value.trim()){msg('Vul een netwerknaam in.');return}
 $('save').disabled=true;
 try{
  const r=await fetch('/api/save',{method:'POST',headers:XR,body:new URLSearchParams(new FormData($('f')))});
  msg(r.ok?'Opgeslagen. De afstandsbediening herstart en verbindt met "'+$('ssid').value+'". Het nieuwe IP-adres vind je op het schermpje bij Instellingen (F3 + F4).':await r.text());
 }catch(e){msg('Opslaan mislukt.')}
 $('save').disabled=false;
};
$('upf').onsubmit=e=>{if(!$('fwfile').files.length){e.preventDefault();msg('Kies eerst een firmware.bin.');return}$('upbtn').disabled=true;$('upbtn').textContent='Bezig… (niet afsluiten)'};
$('reset').onclick=async()=>{
 if(!confirm('Alle instellingen (wifi en Home Assistant) wissen?'))return;
 await fetch('/api/reset',{method:'POST',headers:XR});msg('Gewist. Hij herstart nu in setup-modus.');
};
// Apparaten beheer
let devs=[], favs=[-1,-1,-1,-1];
function renderDevs(){
 const dl=$('devlist');dl.innerHTML='';
 devs.forEach((d,i)=>{
  const r=document.createElement('div');r.style.cssText='display:grid;grid-template-columns:1fr 1fr 28px;gap:8px;margin-bottom:6px;align-items:center';
  r.innerHTML='<input placeholder="light.woonkamer" value="'+esc(d.id)+'" data-i="'+i+'" data-f="id" style="font-size:13px;padding:7px 8px">'
   +'<input placeholder="Woonkamer" value="'+esc(d.name)+'" data-i="'+i+'" data-f="name" style="font-size:13px;padding:7px 8px">'
   +'<button type="button" class="danger" style="padding:4px 0;font-size:16px" data-i="'+i+'">×</button>';
  r.querySelectorAll('input').forEach(inp=>inp.oninput=e=>{devs[+e.target.dataset.i][e.target.dataset.f]=e.target.value});
  r.querySelector('button').onclick=e=>{const n=+e.target.dataset.i;devs.splice(n,1);favs=favs.map(v=>v===n?-1:v>n?v-1:v);renderDevs();renderFavs()};
  dl.appendChild(r);
 });
}
function renderFavs(){
 const fl=$('favs');fl.innerHTML='';
 for(let i=0;i<4;i++){
  const r=document.createElement('div');r.style.cssText='display:flex;align-items:center;gap:8px;margin-bottom:4px';
  let opts='<option value="-1">– geen –</option>';
  devs.forEach((d,j)=>{opts+='<option value="'+j+'"'+(favs[i]===j?' selected':'')+'>'+esc(d.name||d.id)+'</option>'});
  r.innerHTML='<span style="font-size:13px;color:var(--mut);width:28px">F'+(i+1)+'</span><select style="flex:1;padding:7px 8px;border:1px solid var(--line);border-radius:8px;background:var(--bg);color:var(--ink);font:inherit">'+opts+'</select>';
  r.querySelector('select').onchange=e=>{favs[i]=+e.target.value};
  fl.appendChild(r);
 }
}
$('devadd').onclick=()=>{if(devs.length>=8){msg('Maximaal 8 apparaten.');return}devs.push({id:'',name:''});renderDevs();renderFavs()};
$('devsave').onclick=async()=>{
 const clean=devs.filter(d=>d.id.trim());
 const mapped=favs.map(i=>i<0?-1:clean.indexOf(devs[i]));
 try{
  const r=await fetch('/api/entities',{method:'POST',headers:{'Content-Type':'application/json',...XR},body:JSON.stringify({entities:clean.map(d=>d.id.trim()),names:clean.map(d=>d.name.trim()),favorites:mapped})});
  if(!r.ok){msg(await r.text());return}
  msg('Lampen opgeslagen.');loadDevs();
 }catch(e){msg('Opslaan mislukt.')}
};
async function loadDevs(){
 try{
  const d=await (await fetch('/api/entities')).json();
  devs=d.entities||[];favs=d.favorites||[-1,-1,-1,-1];
  renderDevs();renderFavs();
 }catch(e){}
}
load();status();loadDevs();setInterval(status,2000);
</script></body></html>)rawliteral";
