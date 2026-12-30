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
button{font:inherit;white-space:nowrap;border:0;border-radius:8px;padding:10px 14px;background:var(--acc);color:#fff;cursor:pointer}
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
.opt{display:flex;gap:12px;align-items:flex-start;padding:9px 0;border-bottom:1px solid var(--line);margin:0;color:var(--ink);font-size:14.5px;cursor:pointer}
.opt:last-of-type{border:0}
.opt small{display:block;color:var(--mut);font-size:12.5px}
.opt input{width:20px;height:20px;margin:1px 0 0;flex:none;accent-color:var(--acc)}
h3{font-size:13px;margin:12px 0 6px;color:var(--mut);font-weight:600}
.dev{display:grid;grid-template-columns:1fr 40px 40px;gap:6px;margin-bottom:12px;align-items:center}
.dev button{padding:8px 0}
.dev .hint{margin:0;grid-column:1/4;display:flex;justify-content:space-between;gap:8px;align-items:center}
select{padding:7px 8px;border:1px solid var(--line);border-radius:8px;background:var(--bg);color:var(--ink);font:inherit;min-width:0}
.finger{font:12.5px/1.6 ui-monospace,Consolas,monospace;word-break:break-all;background:var(--bg);padding:8px 10px;border-radius:8px;margin:8px 0}
.off{display:none!important}
.dot.off{display:inline-block!important}
#msg{padding:10px 12px;border-radius:8px;margin-bottom:14px;display:none;background:var(--card);border:1px solid var(--acc)}
</style></head><body><main>
<h1 id="title">Wifi-afstandsbediening</h1>
<p class="sub" id="fw">&nbsp;</p>
<div id="msg"></div>

<section><h2>Status</h2>
<div class="row"><span>Wifi</span><span id="s_wifi">…</span></div>
<div class="row"><span>IP-adres</span><span id="s_ip">…</span></div>
<div class="row" data-con="vexon"><span>VEXON</span><span id="s_vexon">…</span></div>
<div class="row" data-con="ha"><span>Home Assistant</span><span id="s_mqtt">…</span></div>
<div class="row"><span>Accu</span><span id="s_bat">…</span></div>
<div class="row"><span>Laatste knop</span><span id="s_key">…</span></div>
</section>

<section><h2>Hoe wil je verbinden?</h2>
<div id="cons"></div>
<h2 style="margin-top:16px">Welke pagina's wil je op het schermpje?</h2>
<div id="opts"></div>
<h2 style="margin-top:16px">In het menu van een lamp</h2>
<div id="menu"></div>
<div class="actions"><button type="button" id="optsave">Keuzes opslaan en herstarten</button></div>
</section>

<form id="f" autocomplete="off">
<section><h2>Thuiswifi</h2>
<button type="button" class="sec" id="scan">Netwerken zoeken</button>
<div class="nets" id="nets"></div>
<label for="ssid">Netwerknaam (SSID)</label>
<input id="ssid" name="ssid" maxlength="32" autocapitalize="none">
<label for="pass">Wachtwoord</label>
<input id="pass" name="pass" type="password" maxlength="64" autocomplete="new-password">
<p class="hint" id="pass_hint">Alleen 2,4 GHz-netwerken werken.</p>
</section>

<section data-con="ha"><h2>Home Assistant (MQTT)</h2>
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
</section>
<section><h2>Naam</h2>
<label for="name">Naam van deze afstandsbediening</label>
<input id="name" name="name" maxlength="40">
<p class="hint">Zo heet hij op je netwerk en in Home Assistant.</p>
</section>
<div class="actions" style="margin-bottom:14px"><button type="submit" id="save">Opslaan en herstarten</button></div>
</form>

<section><h2>Namen en indeling op het schermpje</h2>
<p class="hint" style="margin:0 0 10px">Tik op een naam om hem te veranderen: zo komt hij op het schermpje. Kies per stuk of hij op de pagina Lampen of Apparaten staat. Klik daarna op Opslaan.</p>
<div id="devlist"></div>
<h2 style="margin-top:16px">Sneltoetsen (F1–F4)</h2>
<div id="favs"></div>
<div class="actions"><button type="button" id="devsave">Opslaan</button></div>
</section>

<section data-con="shelly"><h2>Shelly toevoegen</h2>
<p class="hint" style="margin:0 0 8px">Rechtstreeks via je eigen wifi, zonder Home Assistant.</p>
<button type="button" class="sec" id="shfind">Shelly's zoeken</button>
<div class="nets" id="shlist"></div>
<div class="grid" style="grid-template-columns:1fr 1fr">
<div><label for="ship">IP-adres</label><input id="ship" placeholder="bv. 192.168.1.50" inputmode="decimal"></div>
<div><label for="shpass">Wachtwoord</label><input id="shpass" type="password" maxlength="64" autocomplete="new-password" placeholder="alleen als er een is"></div>
</div>
<div class="actions"><button type="button" class="sec" id="shprobe">Uitlezen</button></div>
<p class="hint" id="shmsg"></p>
<div id="shch"></div>
</section>

<section data-con="ble"><h2>Shelly via Bluetooth</h2>
<p class="hint" style="margin:0 0 6px">Zonder wifi. Er komt een klein script op de Shelly te staan. Je ziet "verstuurd", niet of het gelukt is. De Dimmer 2 en andere oude modellen hebben geen Bluetooth.</p>
<div id="blelist"></div>
</section>

<section data-con="net"><h2>Shelly via hun eigen wifi</h2>
<p class="hint" style="margin:0 0 6px">Voor als je thuiswifi er niet is. Kies de hoofd-Shelly (Plus, Pro of nieuwer): die zendt een netwerk uit waar ook je Dimmers op inloggen. Zo'n netwerk kan meestal 4 of 5 apparaten aan.</p>
<label for="netmain">Hoofd-Shelly</label>
<select id="netmain" style="width:100%"></select>
<p class="hint">Klaarzetten verandert de wifi-instellingen van al je Shelly's hieronder: hun eigen netwerk gaat aan met een nieuw wachtwoord, en Dimmers krijgen het netwerk van de hoofd-Shelly als reserve. Je thuiswifi blijft hun eerste keus.</p>
<div class="actions"><button type="button" class="sec" id="netgo">Klaarzetten</button></div>
<div id="netlist"></div>
</section>

<section data-con="vexon"><h2>VEXON</h2>
<div id="vxoff">
<label for="vxhost">Adres van de miniserver</label>
<input id="vxhost" value="vexon.local" autocapitalize="none">
<div class="actions"><button type="button" class="sec" id="vxfind">Zoeken</button></div>
<div id="vxpair" class="off">
<p class="hint">Vergelijk deze vingerafdruk met die in VEXON Config, bij Beveiliging:</p>
<div class="finger" id="vxfp"></div>
<label for="vxcode">Koppelcode (VEXON Config, Beveiliging, Schermen)</label>
<input id="vxcode" autocomplete="off" autocapitalize="none">
<div class="actions"><button type="button" id="vxgo">Klopt, koppelen</button></div>
</div></div>
<div id="vxon" class="off">
<p class="hint" id="vxstate" style="margin:0"></p>
<div class="actions"><button type="button" class="sec" id="vxlist">Lampen ophalen</button><button type="button" class="danger" id="vxbye">Ontkoppelen</button></div>
<div id="vxch"></div>
</div>
<p class="hint" id="vxmsg"></p>
</section>

<section data-con="matter"><h2>Matter: Apple Home en Google Home</h2>
<p class="hint" style="margin:0 0 6px">De afstandsbediening krijgt vier knoppen. Wat ze doen, kies je in de app van Apple of Google. Je hebt een hub nodig, zoals een HomePod, Apple TV of Nest.</p>
<div id="mtstate"></div>
<div class="actions"><button type="button" class="sec" id="mtadd">Knop op het scherm zetten</button><button type="button" class="danger" id="mtbye">Koppelingen wissen</button></div>
</section>

<section data-con="ha"><h2>Lamp uit Home Assistant toevoegen</h2>
<p class="hint" style="margin:0 0 4px">Makkelijker: kies ze in Home Assistant bij Wifi Remote. Hier kan het met de entity_id, maximaal 16.</p>
<div class="grid" style="grid-template-columns:1fr 1fr">
<div><label for="haid">Entity_id</label><input id="haid" placeholder="light.woonkamer" autocapitalize="none"></div>
<div><label for="haname">Naam</label><input id="haname" placeholder="Woonkamer"></div>
</div>
<div class="actions"><button type="button" class="sec" id="devadd">Toevoegen</button></div>
</section>

<section><h2>Accu ijken</h2>
<p class="hint" style="margin:0 0 4px">Alleen nodig als de spanning bovenaan niet klopt met je multimeter. Klopt alleen het percentage niet: laad hem vol en kies op het scherm Instellingen → Accu vol.</p>
<label for="batv">Gemeten spanning (V)</label>
<input id="batv" inputmode="decimal" placeholder="bv. 4,12">
<div class="actions"><button type="button" class="sec" id="batsave">Spanning opslaan</button></div>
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
  $('s_mqtt').innerHTML=s.mqtt.text==='niet ingesteld'?'niet ingesteld':dot(s.mqtt.connected,esc(s.mqtt.text));
  $('s_vexon').innerHTML=vx.paired?dot(vx.online,vx.online?'verbonden':esc(vx.error||'verbinden…')):'nog niet gekoppeld';
  $('s_bat').textContent=s.battery.v.toFixed(2)+' V ('+s.battery.pct+' %)'+(s.battery.charging?' · aan de lader':'');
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
 if(dirty&&!confirm('Je lampenlijst is nog niet opgeslagen. Toch herstarten?'))return;
 if(!$('ssid').value.trim()){msg('Vul een netwerknaam in.');return}
 $('save').disabled=true;
 try{
  const r=await fetch('/api/save',{method:'POST',headers:XR,body:new URLSearchParams(new FormData($('f')))});
  msg(r.ok?'Opgeslagen. De afstandsbediening herstart en verbindt met "'+$('ssid').value+'". Het nieuwe IP-adres vind je op het schermpje bij Instellingen (F3 + F4).':await r.text());
 }catch(e){msg('Opslaan mislukt.')}
 $('save').disabled=false;
};
$('upf').onsubmit=e=>{if(!$('fwfile').files.length){e.preventDefault();msg('Kies eerst een firmware.bin.');return}$('upbtn').disabled=true;$('upbtn').textContent='Bezig… (niet afsluiten)'};
$('batsave').onclick=async()=>{
 try{
  const r=await fetch('/api/battery',{method:'POST',headers:XR,body:new URLSearchParams({v:$('batv').value})});
  msg(r.ok?'Accuspanning opgeslagen.':await r.text());
 }catch(e){msg('Opslaan mislukt.')}
};
$('reset').onclick=async()=>{
 if(!confirm('Alle instellingen (wifi en Home Assistant) wissen?'))return;
 await fetch('/api/reset',{method:'POST',headers:XR});msg('Gewist. Hij herstart nu in setup-modus.');
};
// Lampen
let devs=[],favs=[-1,-1,-1,-1],hosts={},dirty=false;
const isSh=id=>id.startsWith('shelly/'),isHa=id=>/^(light|switch)\./.test(id);
let vx={outputs:[]};
function swap(i,j){[devs[i],devs[j]]=[devs[j],devs[i]];favs=favs.map(v=>v===i?j:v===j?i:v)}
function mark(){dirty=true;$('devsave').textContent='Opslaan *'}
function touch(){mark();render()}
function source(d){
 if(d.id.startsWith('vexon/'))return 'VEXON';
 if(d.id.startsWith('matter/'))return 'Matter-knop '+d.id.slice(7);
 if(!isSh(d.id))return d.id+' · Home Assistant';
 const p=d.id.split('/'),h=hosts[p[1]],n=+p[2].slice(-1);
 return 'Shelly '+(h?h.model+' · '+h.ip:'')+(n?' · uitgang '+(n+1):'');
}
function render(){
 const dl=$('devlist');dl.innerHTML=devs.length?'':'<p class="hint">Nog niets gekozen. Voeg hieronder lampen of apparaten toe.</p>';
 for(const [g,title] of [[0,'Lampen'],[1,'Apparaten']]){
  const at=devs.map((d,i)=>i).filter(i=>(devs[i].group||0)===g);
  if(!at.length)continue;
  const h=document.createElement('h3');h.textContent='Pagina '+title+(opt[g?'devices':'lamps']===false?' (staat uit bij de keuzes)':'');dl.appendChild(h);
  at.forEach((i,n)=>{
   const d=devs[i],r=document.createElement('div');r.className='dev';
   const wifi=isSh(d.id)&&(opt.ble||opt.net)?'<select data-k="route" aria-label="Verbinding">'+['Automatisch','Alleen wifi','Alleen Bluetooth'].map((t,n)=>n==2&&(!opt.ble||(hosts[d.id.split('/')[1]]||{}).gen===1)?'':'<option value="'+n+'"'+((d.route||0)==n?' selected':'')+'>'+t+'</option>').join('')+'</select>':'';
   r.innerHTML='<input aria-label="Naam op het schermpje" placeholder="Naam op het schermpje" value="'+esc(d.name)+'"><button type="button" class="sec" aria-label="Omhoog"'+(n?'':' disabled')+'>↑</button><button type="button" class="danger" aria-label="Verwijderen">×</button><div class="hint"><span>'+esc(source(d))+'</span><span style="display:flex;gap:6px">'+wifi+'<select data-k="group" aria-label="Pagina"><option value="0">Lamp</option><option value="1"'+(g?' selected':'')+'>Apparaat</option></select></span></div>';
   const [up,del]=r.querySelectorAll('button'),inp=r.querySelector('input');
   inp.oninput=()=>{let v=inp.value;while(new TextEncoder().encode(v).length>23)v=[...v].slice(0,-1).join('');if(v!==inp.value)inp.value=v;d.name=v;mark();renderFavs()};
   r.querySelectorAll('select').forEach(s=>s.onchange=()=>{d[s.dataset.k]=+s.value;if(s.dataset.k==='group')touch();else mark()});
   up.onclick=()=>{swap(i,at[n-1]);touch()};
   del.onclick=()=>{devs.splice(i,1);favs=favs.map(v=>v===i?-1:v>i?v-1:v);touch()};
   dl.appendChild(r);
  });
 }
 renderFavs();
}
function renderFavs(){
 const fl=$('favs');fl.innerHTML='';
 for(let i=0;i<4;i++){
  const r=document.createElement('div');r.style.cssText='display:flex;align-items:center;gap:8px;margin-bottom:4px';
  let opts='<option value="-1">– geen –</option>';
  devs.forEach((d,j)=>{opts+='<option value="'+j+'"'+(favs[i]===j?' selected':'')+'>'+esc(d.name||d.id)+'</option>'});
  r.innerHTML='<span style="font-size:13px;color:var(--mut);width:28px">F'+(i+1)+'</span><select aria-label="F'+(i+1)+'" style="flex:1;min-width:0;padding:7px 8px;border:1px solid var(--line);border-radius:8px;background:var(--bg);color:var(--ink);font:inherit">'+opts+'</select>';
  r.querySelector('select').onchange=e=>{favs[i]=+e.target.value;dirty=true;$('devsave').textContent='Opslaan *'};
  fl.appendChild(r);
 }
}
function addDev(id,name){
 if(devs.some(d=>d.id===id))return 'Die staat al in de lijst.';
 if(devs.length>=24)return 'Maximaal 24 lampen en apparaten.';
 if(isHa(id)&&devs.filter(d=>isHa(d.id)).length>=16)return 'Maximaal 16 via Home Assistant.';
 devs.push({id,name,route:0,group:/^switch\.|\/relay\d$/.test(id)?1:0});touch();return '';
}
$('devadd').onclick=()=>{
 const id=$('haid').value.trim();
 if(!/^(light|switch)\.[a-z0-9_]+$/.test(id)){msg('Vul een entity_id in die begint met light. of switch.');return}
 const e=addDev(id,$('haname').value.trim()||id.split('.')[1]);
 if(e)msg(e);else{$('haid').value=$('haname').value='';msg('Toegevoegd. Vergeet niet op Opslaan te klikken.')}
};
$('devsave').onclick=async()=>{
 try{
  const r=await fetch('/api/entities',{method:'POST',headers:{'Content-Type':'application/json',...XR},body:JSON.stringify({entities:devs.map(d=>d.id),names:devs.map(d=>d.name.trim()),favorites:favs,routes:devs.map(d=>d.route||0),groups:devs.map(d=>d.group||0)})});
  if(!r.ok){msg(await r.text());return}
  dirty=false;$('devsave').textContent='Opslaan';msg('Opgeslagen. Het schermpje is bijgewerkt.');loadDevs();
 }catch(e){msg('Opslaan mislukt.')}
};
addEventListener('beforeunload',e=>{if(dirty)e.preventDefault()});
async function loadDevs(){
 try{
  const d=await (await fetch('/api/entities')).json(),s=await (await fetch('/api/shelly')).json();
  hosts=s.hosts;devs=d.entities||[];favs=d.favorites||[-1,-1,-1,-1];
  render();hostLists(s);
 }catch(e){}
}
// Shelly's
const wait=ms=>new Promise(r=>setTimeout(r,ms));
async function shWait(key){
 for(let i=0;i<(key==='working'?300:60);i++){
  await wait(400);
  try{const s=await (await fetch('/api/shelly')).json();if(key==='working')hostLists(s);if(!s[key]){hosts=s.hosts;hostLists(s);return s}}catch(e){}
 }
 throw 0;
}
$('shfind').onclick=async()=>{
 const b=$('shfind'),n=$('shlist');b.disabled=true;b.textContent='Zoeken… (ongeveer 6 seconden)';
 try{
  await fetch('/api/shelly/find',{method:'POST',headers:XR});
  const s=await shWait('searching');
  n.innerHTML=s.found.length?'':'<div>'+(s.wifi?'Niets gevonden. Vul het IP-adres hieronder in.':'Geen wifi: verbind hem eerst met je thuisnetwerk.')+'</div>';
  s.found.sort((a,b)=>a.name.localeCompare(b.name)).forEach(f=>{const d=document.createElement('div');
   d.innerHTML='<span>'+esc(f.name)+'</span><span>'+esc(f.ip)+'</span>';
   d.onclick=()=>{$('ship').value=f.ip;$('shpass').value='';probe()};n.appendChild(d)});
  n.style.display='block';
 }catch(e){msg('Zoeken mislukt, probeer het nog eens.')}
 b.disabled=false;b.textContent='Opnieuw zoeken';
};
async function probe(){
 const b=$('shprobe'),m=$('shmsg'),c=$('shch');b.disabled=true;m.textContent='Uitlezen…';c.innerHTML='';
 try{
  const r=await fetch('/api/shelly/probe',{method:'POST',headers:XR,body:new URLSearchParams({ip:$('ship').value.trim(),pass:$('shpass').value})});
  if(!r.ok)m.textContent=await r.text();
  else{
   const p=(await shWait('probing')).probe;
   if(p.auth){m.textContent=$('shpass').value?'Het wachtwoord klopt niet.':'Deze Shelly heeft een wachtwoord. Vul het in en klik op Uitlezen.';$('shpass').focus()}
   else if(p.https)m.textContent='Bij deze Shelly staat Enhanced Security aan. Zet dat uit in zijn instellingen; versleuteld verbinden kan nog niet.';
   else if(p.error)m.textContent=p.error==='Reageert niet'?'Geen antwoord op dit adres.':'Dit lijkt geen Shelly die hij kan bedienen.';
   else if(!p.channels.length)m.textContent='Shelly '+p.model+' heeft geen lamp of schakelaar die hij kan bedienen.';
   else{
    m.textContent='Shelly '+p.model+': kies wat erop moet. Zet er niets op dat niet per ongeluk uit mag, zoals een boiler.'+(opt.vexon?' Staat de lamp al via VEXON op het scherm? Dan hoef je niets toe te voegen: hij is nu ook bekend als reserve.':'');
    p.channels.forEach(ch=>lamp(c,ch.id,ch.name,ch.id.includes('/light')?'(dimbaar)':'(aan/uit)',()=>m.textContent='Toegevoegd. Klik bij Namen en indeling op Opslaan als je klaar bent.'));
   }
  }
 }catch(e){m.textContent='Uitlezen mislukt, probeer het nog eens.'}
 b.disabled=false;
}
$('shprobe').onclick=probe;
// Keuzes
let opt={};
const CONS=[['shelly',"Shelly via wifi",'Rechtstreeks, zonder Home Assistant'],['vexon','VEXON','Je eigen miniserver'],['ha','Home Assistant','Via MQTT'],
 ['ble','Shelly via Bluetooth','Werkt zonder wifi, je ziet niet of het gelukt is'],['net','Shelly via hun eigen wifi','Werkt zonder thuiswifi, ook voor Dimmers'],['matter','Matter','Knoppen voor Apple Home en Google Home. Kan niet samen met Bluetooth']];
const HA=['media','house','notify'];
const OPTS=[['lamps','Lampen','Aan, uit en dimmen'],['devices','Apparaten','Stekkers en schakelaars, aan en uit'],['media','Muziek','Afspelen, volume en volgende nummer, via Home Assistant'],['house','Huis','Stroom en temperatuur, via Home Assistant'],['notify','Meldingen','Berichten uit Home Assistant'],['help','Uitleg','Wat elke knop doet']];
const MENU=[['timers','Timers','Vanzelf uit na een tijd, of om een tijdstip']];
function showOpts(){
 for(const [box,l] of [['cons',CONS],['opts',OPTS],['menu',MENU]]){
  $(box).innerHTML=l.map(([k,t,u])=>'<label class="opt"><input type="checkbox" id="o_'+k+'"'+(opt[k]?' checked':'')+'><span>'+t+'<small>'+u+'</small></span></label>').join('');
 }
 const pick=k=>$('o_'+k);
 pick('ble').onchange=()=>{if(pick('ble').checked){pick('matter').checked=false;pick('shelly').checked=true}};
 pick('net').onchange=()=>{if(pick('net').checked)pick('shelly').checked=true};
 pick('matter').onchange=()=>{if(pick('matter').checked)pick('ble').checked=false};
 pick('shelly').onchange=()=>{if(!pick('shelly').checked)pick('ble').checked=pick('net').checked=false};
 const ha=()=>HA.forEach(k=>{pick(k).disabled=!pick('ha').checked;pick(k).parentNode.style.opacity=pick('ha').checked?1:.45});
 pick('ha').onchange=ha;ha();
 document.querySelectorAll('[data-con]').forEach(e=>e.classList.toggle('off',!opt[e.dataset.con]));
}
$('optsave').onclick=async()=>{
 if(!OPTS.some(([k])=>$('o_'+k).checked&&!$('o_'+k).disabled)){msg('Kies minstens een pagina voor het schermpje.');return}
 if(dirty&&!confirm('Je lampenlijst is nog niet opgeslagen. Toch herstarten?'))return;
 const o={};[...CONS,...OPTS,...MENU].forEach(([k])=>o[k]=$('o_'+k).checked);
 try{
  const r=await fetch('/api/options?restart=1',{method:'POST',headers:{'Content-Type':'application/json',...XR},body:JSON.stringify(o)});
  if(!r.ok){msg(await r.text());return}
  dirty=false;msg('Opgeslagen. Hij herstart; deze pagina ververst zo vanzelf.');setTimeout(()=>location.reload(),9000);
 }catch(e){msg('Opslaan mislukt.')}
};
const post=async(u,d)=>{const r=await fetch(u,{method:'POST',headers:XR,body:new URLSearchParams(d||{})});if(!r.ok)throw new Error(await r.text())};
function lamp(box,id,name,kind,after){
 const d=document.createElement('div');d.className='row';d.style.alignItems='center';
 d.innerHTML='<span style="color:var(--ink);white-space:normal">'+esc(name)+' <small>'+kind+'</small></span><button type="button" class="sec">Toevoegen</button>';
 const k=d.querySelector('button'),set=()=>{const h=devs.some(x=>x.id===id);k.disabled=h;k.textContent=h?'Staat erop':'Toevoegen'};set();
 k.onclick=()=>{const n=new TextDecoder().decode(new TextEncoder().encode(name).slice(0,23)).replace(/\uFFFD+$/,'');const e=addDev(id,n);if(e)msg(e);else after();set()};
 box.appendChild(d);
}
// Bluetooth en eigen wifi
function hostLists(s){
 const st=s.steps||{},rows=Object.entries(s.hosts),name=([m,h])=>'Shelly '+esc(h.model)+' <small style="color:var(--mut)">'+esc(h.ip)+'</small>';
 const b=$('blelist'),keep=$('netmain').value;b.innerHTML=rows.length?'':'<p class="hint">Voeg eerst een Shelly toe.</p>';
 rows.forEach(x=>{const [m,h]=x,d=document.createElement('div');d.className='row';d.style.alignItems='center';
  d.innerHTML='<span style="color:var(--ink);white-space:normal">'+name(x)+'</span>'+(h.gen===1?'<span class="hint" style="margin:0">geen Bluetooth</span>':'<button type="button" class="'+(h.ble?'danger':'sec')+'">'+(h.ble?'Weghalen':'Aanzetten')+'</button>');
  const k=d.querySelector('button');if(k){k.disabled=s.working;k.onclick=async()=>{const on=!h.ble;
   if(on&&!confirm('Er komt een script "afstandsbediening" op deze Shelly. Doorgaan?'))return;
   try{await post('/api/shelly/ble',{mac:m,on:on?1:0});const e=(await shWait('working')).steps[m];msg(e==='klaar'?(on?'Bluetooth staat klaar op deze Shelly.':'Het script is van de Shelly gehaald.'):'Niet gelukt: '+e+'.')}catch(e){msg(e.message||'Niet gelukt.')}}}
  b.appendChild(d)});
 const main=rows.filter(([,h])=>h.gen>1);
 $('netmain').innerHTML=main.length?main.map(([m,h])=>'<option value="'+m+'"'+((keep?m===keep:h.main)?' selected':'')+'>'+esc(h.model)+' · '+esc(h.ip)+'</option>').join(''):'<option value="">Voeg eerst een Plus, Pro of nieuwer toe</option>';
 $('netgo').disabled=!main.length||s.working;
 const anyMain=rows.some(([,h])=>h.main);
 $('netlist').innerHTML=rows.map(x=>{const [m,h]=x;const t=st[m]||(h.net?'netwerk '+h.net:h.gen===1&&anyMain?'reservewifi ingesteld?':'nog niet');return '<div class="row"><span style="color:var(--ink);white-space:normal">'+name(x)+(h.main?' (hoofd)':'')+'</span><span>'+esc(t)+'</span></div>'}).join('');
}
$('netgo').onclick=async()=>{
 if(!confirm('De wifi-instellingen van je Shelly\'s worden aangepast: hun eigen netwerk krijgt een nieuw wachtwoord en Dimmers krijgen een reservewifi. Doorgaan?'))return;
 try{await post('/api/shelly/net',{mac:$('netmain').value});const s=await shWait('working'),f=Object.values(s.steps).filter(x=>x!=='klaar').length;
  msg(f?f+' van je Shelly\'s lukte niet. Kijk hieronder welke.':'Alles staat klaar. Test het door je router even uit te zetten.')}catch(e){msg(e.message||'Niet gelukt.')}
};
// VEXON
async function vexon(waitFor){
 for(let i=0;i<40;i++){
  try{vx=await (await fetch('/api/vexon')).json()}catch(e){}
  if(!waitFor||!vx.busy)break;
  await wait(400);
 }
 $('vxoff').classList.toggle('off',vx.paired);$('vxon').classList.toggle('off',!vx.paired);
 $('vxpair').classList.toggle('off',!vx.fingerprint);$('vxfp').textContent=vx.fingerprint||'';
 $('vxstate').textContent=vx.paired?'Gekoppeld met '+vx.host+'.':'';
 $('vxmsg').textContent=vx.error||'';
 const c=$('vxch');c.innerHTML='';
 if(vx.paired&&vx.outputs.length){
  c.innerHTML='<p class="hint">Zet er niets op dat niet per ongeluk uit mag, zoals een boiler.</p>';
  vx.outputs.forEach(o=>lamp(c,o.id,o.name,o.dim?'(dimbaar)':'(aan/uit)',()=>$('vxmsg').textContent='Toegevoegd. Klik bij Namen en indeling op Opslaan als je klaar bent. Voeg de Shelly ook toe bij Shelly toevoegen, dan werkt hij door als VEXON weg is.'));
 }
}
const vxDo=(b,u,d)=>async()=>{$(b).disabled=true;$('vxmsg').textContent='Even geduld…';try{await post(u,d());await vexon(1)}catch(e){$('vxmsg').textContent=e.message||'Niet gelukt.'}$(b).disabled=false};
$('vxfind').onclick=vxDo('vxfind','/api/vexon/find',()=>({host:$('vxhost').value}));
$('vxgo').onclick=vxDo('vxgo','/api/vexon/pair',()=>({code:$('vxcode').value}));
$('vxlist').onclick=vxDo('vxlist','/api/vexon/list',()=>({}));
$('vxbye').onclick=()=>{if(confirm('VEXON ontkoppelen? Trek het scherm ook in bij VEXON Config, Beveiliging.'))vxDo('vxbye','/api/vexon/forget',()=>({}))()};
// Matter
async function matter(){
 try{
  const m=await (await fetch('/api/matter')).json(),b=$('mtstate');
  let h=dot(m.linked,m.paired?(m.linked?'Gekoppeld, de hub luistert':'Gekoppeld, wachten op de hub'):m.started?'Nog niet gekoppeld':'Start zodra er wifi is');
  if(m.qr){const n=m.qr.length;h+='<svg viewBox="-3 -3 '+(n+6)+' '+(n+6)+'" width="190" role="img" aria-label="QR-code voor Matter" style="display:block;margin:12px 0;background:#fff;border-radius:8px"><path fill="#000" d="'+m.qr.map((r,y)=>[...r].map((c,x)=>c==='1'?'M'+x+' '+y+'h1v1h-1z':'').join('')).join('')+'"/></svg>'}
  if(m.code)h+='<div class="row"><span>Koppelcode</span><span><b>'+esc(m.code)+'</b></span></div><p class="hint">Voeg in de app van Apple of Google een apparaat toe en scan de code. De app waarschuwt dat het apparaat niet gecertificeerd is; dat klopt bij zelfbouw. Voor Google Home moet je eerst een eigen project maken in de Google Home Developer Console, met leverancier FFF1 en product 8000.</p>';
  b.innerHTML=h;
 }catch(e){}
}
$('mtadd').onclick=()=>{for(let i=1;i<5;i++)if(!devs.some(d=>d.id==='matter/'+i)){const e=addDev('matter/'+i,'Knop '+i);msg(e||'Knop '+i+' toegevoegd. Geef hem een naam en klik op Opslaan.');return}msg('Alle vier de knoppen staan er al op.')};
$('mtbye').onclick=async()=>{if(!confirm('Alle Matter-koppelingen wissen? Hij herstart daarna.'))return;try{await post('/api/matter/forget');msg('Gewist. Verwijder hem ook in de app.')}catch(e){msg('Niet gelukt.')}};
async function start(){
 try{opt=await (await fetch('/api/options')).json()}catch(e){}
 showOpts();await loadDevs();
 if(opt.vexon){await vexon();setInterval(()=>{if(!vx.busy&&vx.paired)fetch('/api/vexon').then(r=>r.json()).then(v=>{vx.online=v.online;vx.error=v.error}).catch(()=>{})},5000)}
 if(opt.matter){matter();setInterval(matter,5000)}
}
load();status();start();setInterval(status,2000);
</script></body></html>)rawliteral";
