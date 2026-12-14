// SPDX-FileCopyrightText: 2026 Open Agriculture Technology Collective
// SPDX-License-Identifier: Apache-2.0
// The OAT Tower Controller control page, served at "/" inside the core's page shell.
//
// It lives in a header on purpose: the Arduino builder scans the .ino for
// functions to prototype, and it reads the JavaScript inside a raw string as C.
// The two tower sections are written once, as a template the script copies.
#pragma once
#include <Arduino.h>

static const char TIMER_PAGE[] PROGMEM = R"HTML(
<style>
.seg{display:flex;gap:.35rem;margin:.3rem 0}.seg button{flex:1;padding:.6rem .2rem;border-radius:8px;border:1px solid #344743;background:#0f1413;color:#e7efe9;font-size:.9rem;cursor:pointer}
.seg button.on{background:#2e7d54;border-color:#2e7d54}
.act{display:grid;grid-template-columns:repeat(3,1fr);gap:.4rem}
.act button,.go{padding:.85rem .2rem;border-radius:8px;border:1px solid #344743;background:#1d2b29;color:#e7efe9;font-size:.95rem;cursor:pointer}
.act button:active,.go:active{background:#2e7d54}
.state{font-size:1rem;margin:.1rem 0 .5rem;color:#e7efe9}
.pump{font-size:1.4rem;font-weight:600;color:#bfe3c8;margin:.2rem 0}
.dot{display:inline-block;width:.7rem;height:.7rem;border-radius:50%;margin-right:.45rem;background:#344743;vertical-align:middle}
.dot.live{background:#3fb6e0;box-shadow:0 0 8px #3fb6e0}
.hms{display:grid;grid-template-columns:repeat(3,1fr);gap:.4rem}.hms label{margin-top:0}.hms input{text-align:center}
.pair{display:grid;grid-template-columns:auto 1fr;gap:.2rem .6rem;align-items:center;font-size:.85rem;color:#9fb8a6}
.row2{display:grid;grid-template-columns:2fr 1fr;gap:.4rem;align-items:end}
.two{display:grid;grid-template-columns:1fr 1fr;gap:.4rem}
input[type=range]{padding:0;accent-color:#2e7d54}
.log{font-size:.8rem;color:#9fb8a6;line-height:1.6;margin-top:.3rem}.log b{color:#e7efe9;font-weight:500}
.tower{border:1px solid #344743;border-radius:10px;padding:.6rem .7rem;margin:.8rem 0}
.hide{display:none}.warn{color:#f0b35a}
.plugrow{display:grid;grid-template-columns:1fr auto auto;gap:.4rem;align-items:center;margin:.35rem 0;font-size:.9rem}
.plugrow button,.plugrow select{padding:.5rem .6rem;border-radius:8px;border:1px solid #344743;background:#1d2b29;color:#e7efe9;cursor:pointer}
.chk{display:flex;gap:.5rem;align-items:center;margin:.4rem 0;font-size:.9rem}.chk input{width:auto}
</style>
<h1>Tower Controller</h1>
<div class="pair"><span>Clock</span><b id="clk">&ndash;</b><span>Farm Wi-Fi</span><b id="net">&ndash;</b></div>
<div class="muted bad" id="note"></div>
<div id="towers"></div>
<label class="chk"><input type="checkbox" id="two"> A second tower on this controller</label>

<template id="tt">
<div class="tower">
<h2 data-k="title">Tower</h2>
<div class="pump"><span class="dot" data-k="dot"></span><span data-k="pump">&hellip;</span></div>
<div class="state" data-k="why">Connecting&hellip;</div>
<div class="act"><button data-a="run">Water now</button><button data-a="stop">Stop watering</button><button data-a="check">Pump test</button></div>
<div class="row2"><div><label>Snooze the pump (a reservoir change)</label><select data-k="pmin"><option value="15">15 minutes</option><option value="30" selected>30 minutes</option><option value="60">1 hour</option><option value="120">2 hours</option><option value="240">4 hours</option></select></div>
<button class="go" data-k="pause">Snooze</button></div>
<div class="muted" data-k="acted">&nbsp;</div>
<div class="pair"><span>Water</span><b data-k="water">&ndash;</b></div>
<h3>Lights</h3>
<label class="chk"><input type="checkbox" data-k="sched"> The lights are on a schedule</label>
<div data-k="schedrow"><div class="two"><div><label>On at</label><input type="time" data-k="on"></div><div><label>Off at</label><input type="time" data-k="off"></div></div>
<div class="muted" data-k="schedwhy"></div></div>
<label>Start from a pattern</label><select data-k="preset"><option value="">Choose one, then change any number</option>
<option value="240,1800,120,3480">Day 4 min on, 30 off &middot; night 2 on, 58 off</option>
<option value="600,3000,600,10200">Day 10 min on, 50 off &middot; night 10 on, 2 h 50 off</option>
<option value="300,2700,300,2700">5 min on, 45 off, day and night (indoor tower)</option>
<option value="180,720,180,720">3 min on, 12 off, day and night (outdoor tower)</option></select>
<div class="muted">Patterns growers and tower makers use. The tower&rsquo;s own instructions come first.</div>
<h3>While the lights are on</h3>
<div class="seg" data-k="dm"><button data-v="0">Cycle</button><button data-v="1">Always on</button><button data-v="2">Off</button></div>
<div data-k="dcyc"><label>Water for</label><div class="hms" data-k="drun"></div><label>Then rest for</label><div class="hms" data-k="drest"></div></div>
<h3>While the lights are off</h3>
<div class="seg" data-k="nm"><button data-v="0">Cycle</button><button data-v="1">Always on</button><button data-v="2">Off</button></div>
<div data-k="ncyc"><label>Water for</label><div class="hms" data-k="nrun"></div><label>Then rest for</label><div class="hms" data-k="nrest"></div></div>
<div class="muted bad" data-k="terr"></div>
</div>
</template>
<div class="muted">Waterings 1 second to 12 hours, rests 5 seconds to 12 hours. A change applies at once.</div>

<h2>Light sensor</h2>
<div id="ldrrow">
<div class="pair"><span>Light now</span><b id="lightnow">&ndash;</b><span>It sees</span><b id="daynight">&ndash;</b></div>
<label>Counts as dark below <span id="duskv"></span>% and light again above <span id="onv"></span>%</label><input type="range" id="dusk" min="2" max="90">
<div class="muted">Or teach it: <a href="#" id="teachon">The lights are on now</a> &middot; <a href="#" id="teachoff">The lights are off now</a>. <span id="taught"></span></div>
<div class="muted">A tower on a lights schedule takes day and night from the schedule; the sensor then checks the lights came on. Without a schedule (or before the clock is set) the sensor decides, as on the 2.0 timer.</div>
<div class="muted warn" id="proof"></div>
<div class="muted bad" id="stuck"></div>
</div>
<div class="muted" id="noldr"></div>
<label>When day and night change</label>
<select id="change"><option value="0">Start the new pattern now, with a watering</option><option value="1">Finish the watering or rest under way first (Always on and Off switch at once)</option></select>
<label>When the power comes back</label>
<select id="power"><option value="0">Water first, then carry on</option><option value="1">Rest first, then carry on</option></select>

<h2>Smart plugs</h2>
<div class="muted">Up to four Tasmota plugs on this controller's own Wi-Fi: a pump and the lights for each tower. Each keeps its own safe state if the controller goes quiet.</div>
<div id="plugs"></div>
<div class="row2"><div class="muted" id="plugmsg">&nbsp;</div><button class="go" id="find">Find plugs</button></div>
<div id="found"></div>

<h2>Sensors</h2>
<div id="sens" class="log">&ndash;</div>
<div id="co2row" class="hide"><div class="muted">CO2 self-calibration is <b id="asc"></b>. To calibrate: take the sensor outdoors (or to an open window) for 3 minutes, then press. <span id="co2warm"></span></div>
<button class="go" id="co2cal">Calibrate CO2 in fresh air (420 ppm)</button><div class="muted" id="co2msg"></div></div>
<div id="btrow" class="hide"><h3>Bluetooth sensors</h3><div class="muted">Up to four, by address. Only the ones you keep are listened to.</div>
<div id="heard"></div><div class="row2"><div class="muted" id="btmsg">&nbsp;</div><button class="go" id="btfind">Find Bluetooth sensors</button></div></div>

<h2>Clock</h2>
<div class="muted">The controller takes the time from the internet once it is on the farm's Wi-Fi, and the time zone from this phone. Until then it uses this phone's clock.</div>
<label class="chk"><input type="checkbox" id="stdtime"> Keep standard time all year (no daylight saving: the lights schedule never moves an hour)</label>
<div class="muted" id="clkmsg"></div>

<h2>What it did</h2>
<div class="log" id="log"></div>
<div class="muted" id="wire"></div>
<p class="muted" style="text-align:center;margin-top:1.2rem"><a href="/setup">Setup</a> &middot; <a href="/status">Status</a> &middot; fw <span id="fw"></span></p>
<p class="muted" style="text-align:center" id="mem"></p>
<script>
var S=null,T=0,busy=0,q={},qt=0,qtw=0,sig='',TW=[];
var EV=['Powered up','Watered','Lights on','Lights off','Paused','Resumed','A step ran long and was ended','Settings changed','Plug paired','Plug off the network','Plug back','Plug was in the wrong state and was put right','Plug forgotten','Water LOW: check and refill','Water back up','The lights should be on, but the light sensor sees dark','Time zone set','CO2 calibrated'];
var ROLE=['Tower 1 pump','Tower 1 lights','Tower 2 pump','Tower 2 lights'];
function $(i){return document.getElementById(i)}
function K(t,k){return TW[t].querySelector('[data-k="'+k+'"]')}
var pairT=0;
function F(u,o,ms){o=o||{};var c=window.AbortController?new AbortController():null,t;if(c){o.signal=c.signal;t=setTimeout(function(){c.abort()},ms||8000)}
 return fetch(u,o).then(function(r){clearTimeout(t);return r},function(e){clearTimeout(t);throw e})}
function post(u,b){return F(u,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:b||''}).then(function(r){return r.json()})}
function send(t,k,v){if(qtw!==t)flush();qtw=t;q[k]=v;clearTimeout(qt);qt=setTimeout(flush,250)}
function flush(){if(!Object.keys(q).length)return;var b='t='+qtw+'&'+Object.keys(q).map(function(k){return k+'='+encodeURIComponent(q[k])}).join('&');q={};busy++;
 post('/api/set',b).then(function(s){busy--;S=s;T=Date.now();render(1);side()}).catch(function(){busy--})}
function when(ms){var a=S.up-ms;if(a<0)a+=4294967296;var d=new Date(T-a);return d.toLocaleTimeString([],{hour:'numeric',minute:'2-digit'})}
function hms(s){var h=Math.floor(s/3600),m=Math.floor(s/60)%60,x=s%60;return (h?h+':'+(m<10?'0':''):'')+m+':'+(x<10?'0':'')+x}
function hm(m){return (m/60|0)+':'+('0'+m%60).slice(-2)}
function tval(m){return ('0'+(m/60|0)).slice(-2)+':'+('0'+m%60).slice(-2)}
function esc(s){var e=document.createElement('b');e.textContent=s;return e.innerHTML}
function hmsBox(t,k){var d=K(t,k);d.innerHTML=['hours','minutes','seconds'].map(function(u,i){return '<div><input type="number" inputmode="numeric" min="0" max="'+(i?59:12)+'" data-u="'+i+'"><span class="muted">'+u+'</span></div>'}).join('');
 [].forEach.call(d.querySelectorAll('input'),function(e){e.onchange=function(){var v=d.querySelectorAll('input'),s=(+v[0].value||0)*3600+(+v[1].value||0)*60+(+v[2].value||0),run=k.indexOf('run')>0,lo=run?1:5;
  if(s<lo||s>43200){K(t,'terr').textContent=(run?'A watering':'A rest')+' must be '+(run?'1 second':'5 seconds')+' to 12 hours.';return}K(t,'terr').textContent='';send(t,k,s)}})}
function fill(t,k,s){var v=K(t,k).querySelectorAll('input');[Math.floor(s/3600),Math.floor(s/60)%60,s%60].forEach(function(x,i){if(v[i]!==document.activeElement)v[i].value=x})}
function build(){var tpl=$('tt');for(var t=0;t<2;t++){var n=tpl.content.firstElementChild.cloneNode(true);$('towers').appendChild(n);TW[t]=n;
 (function(t){K(t,'title').textContent='Tower '+(t+1);['drun','drest','nrun','nrest'].forEach(function(k){hmsBox(t,k)});
 ['dm','nm'].forEach(function(k){[].forEach.call(K(t,k).children,function(b){b.onclick=function(){send(t,k,b.dataset.v)}})});
 [].forEach.call(TW[t].querySelectorAll('.act button'),function(b){b.onclick=function(){post('/api/do','a='+b.dataset.a+'&t='+t).then(function(r){K(t,'acted').textContent=r.result})}});
 K(t,'pause').onclick=function(){var a=(S&&S.t[t].phase==4)?'resume':'pause';post('/api/do','a='+a+'&t='+t+'&m='+K(t,'pmin').value).then(function(r){K(t,'acted').textContent=r.result})};
 K(t,'sched').onchange=function(){send(t,'sched',this.checked?1:0)};
 K(t,'preset').onchange=function(){var v=this.value.split(',');if(v.length==4){send(t,'dm',0);send(t,'drun',+v[0]);send(t,'drest',+v[1]);send(t,'nm',0);send(t,'nrun',+v[2]);send(t,'nrest',+v[3])}this.value=''};
 ['on','off'].forEach(function(k){K(t,k).onchange=function(){var p=this.value.split(':');if(p.length==2)send(t,k,(+p[0])*60+(+p[1]))}});
 })(t)}}
function srcText(x){return x.src==0?'from the schedule':x.src==1?'from the light sensor':'no schedule or sensor: the lights-on pattern'}
function render(all){
 $('fw').textContent=S.fw+(S.ble?' + Bluetooth':'');
 if(S.mem){var M=S.mem;$('mem').textContent='Memory: '+(M.free/1024|0)+' KB free, largest block '+(M.big/1024|0)+' KB'+(M.low?' · lowest '+M.low+' bytes at '+when(M.at)+', after '+M.what:'')}$('note').textContent=S.note;
 $('clk').textContent=S.clock.now+(S.clock.ok?'':S.clock.set?'':' (open this page on a phone with the right time)');
 var N=S.net;$('net').textContent=N.wifi?'on, '+N.ip+(N.pushago>=0?(N.lastok?' · last push OK ':' · last push failed ')+N.pushago+' s ago':' · no push yet'):'not joined (set it on Setup; the controller runs without it)';
 for(var t=0;t<2;t++){var x=S.t[t],el=TW[t];el.className='tower'+(t==1&&S.towers<2?' hide':'');
  K(t,'pump').textContent=x.pump?'Pump on':'Pump off';K(t,'dot').className='dot'+(x.pump?' live':'');K(t,'why').textContent=x.why;
  K(t,'pause').textContent=x.phase==4?'Resume now':'Snooze';
  K(t,'water').textContent=!x.float?'no float (set a pin on Setup)':x.water<0?'checked once the pump has rested 2 minutes':x.water?'LOW: check and refill':'OK';
  K(t,'water').className=x.water==1?'bad':'';
  K(t,'schedrow').className=x.sched?'':'hide';
  K(t,'schedwhy').textContent=x.sched?(S.clock.ok?'Day and night for the pumps come from this schedule. Lights '+(x.lights==1?'on now.':'off now.'):'The schedule starts once the clock is set.'):'';
  if(all){['dm','nm'].forEach(function(k){var m=k=='dm'?x.day.m:x.night.m;[].forEach.call(K(t,k).children,function(b){b.className=(b.dataset.v==m)?'on':''});K(t,k=='dm'?'dcyc':'ncyc').className=m==0?'':'hide'});
   fill(t,'drun',x.day.run);fill(t,'drest',x.day.rest);fill(t,'nrun',x.night.run);fill(t,'nrest',x.night.rest);
   K(t,'sched').checked=!!x.sched;['on','off'].forEach(function(k){var e=K(t,k);if(e!==document.activeElement)e.value=tval(x[k])})}}
 $('two').checked=S.towers==2;
 $('lightnow').textContent=S.light<0?'reading':S.light+'%';$('daynight').textContent=S.light<0?'reading':(S.dark?'dark':'light');
 $('ldrrow').className=S.ldr?'':'hide';$('noldr').textContent=S.ldr?'':'No light sensor is set (a pin on Setup). A tower without a lights schedule runs its lights-on pattern all the time.';
 $('proof').textContent=S.proof?'A lights plug says the lights are on, but the sensor has seen dark for 3 minutes. Check the fixture, its driver and the plug.':'';
 $('stuck').textContent=S.stuck?'The light has not changed for over a day (it read '+S.lo+' to '+S.hi+'%). Is the sensor unplugged, can it see the lights, or is the switch point outside that range?':'';
 $('log').innerHTML=S.log.length?S.log.slice(0,24).map(function(e){var t=EV[e[1]]||'?';
   if(e[1]==1)t+=' '+hms(e[3]);if(e[1]==4)t+=' for '+e[3]+' min';if(e[1]>=8&&e[1]<=12)t+=': '+ROLE[e[3]];if(e[1]==17)t+=' to '+e[3]+' ppm';
   var tw=(S.towers==2&&[1,2,3,4,5,13,14].indexOf(e[1])>=0)?'Tower '+(e[2]+1)+': ':'';return '<b>'+when(e[0])+'</b> '+tw+t}).join('<br>'):'Nothing yet.';
 $('wire').textContent='If the board fails or loses power, a relay-wired pump '+(S.nc?'keeps running (wired to NC).':'stops (wired to NO).')+' Each smart plug does what you chose for it, about two minutes after the controller goes quiet.';
 $('plugs').innerHTML=S.plugs.map(function(P,k){if(k>=2&&S.towers<2&&!P.have)return '';var light=k%2==1,opts=light?[[0,'Keep the schedule'],[1,'Lights on'],[2,'Lights off']]:[[1,'Keeps running'],[0,'Stops']];
  return '<div class="tower"><b>'+ROLE[k]+'</b> <span class="muted">'+(!P.have?'not paired':P.mac+(P.up?' · answering'+(P.ago>=0?', '+P.ago+' s ago':''):' · not answering')+(P.up&&!P.set?' · sending its settings':'')+(P.note?' · '+esc(P.note):''))+'</span>'+
  (P.have?'<div class="muted">If the controller goes quiet, '+(light?'these lights':'this pump')+':</div><div class="seg">'+opts.map(function(o){return '<button data-r="'+k+'" data-v="'+o[0]+'" class="'+(P.fail==o[0]?'on':'')+'">'+o[1]+'</button>'}).join('')+'</div><a href="#" data-forget="'+k+'" class="muted">Forget this plug</a>':'')+'</div>'}).join('');
 [].forEach.call($('plugs').querySelectorAll('.seg button'),function(b){b.onclick=function(){post('/api/plug','a=fail&role='+b.dataset.r+'&v='+b.dataset.v).then(function(r){$('plugmsg').textContent=r.result})}});
 [].forEach.call($('plugs').querySelectorAll('[data-forget]'),function(a){a.onclick=function(e){e.preventDefault();if(confirm('Forget this plug? It keeps its last settings until it is paired again.'))plugAct('a=forget&role='+a.dataset.forget)}});
 if(S.pairing||S.pairwait||(S.pairago>=0&&S.pairago<300)){if(S.pairmsg)$('plugmsg').textContent=S.pairmsg}
 if(pairT&&!S.pairing&&!S.pairwait&&S.pairago>=0)pairT=0;
 var s=S.s,h=[];s.ds.forEach(function(d,i){h.push('Water probe '+(i+1)+' <b>'+(d.t===null?'no reading':d.t.toFixed(1)+' °C')+'</b> <span class="muted">'+d.id+'</span>')});
 s.sht.forEach(function(d){h.push('Air <b>'+(d.t===null?'no reading':d.t.toFixed(1)+' °C, '+d.h.toFixed(0)+'% RH')+'</b> <span class="muted">'+d.id+'</span>')});
 if(s.co2)h.push('CO2 <b>'+(s.co2.ppm===null?'warming up':s.co2.ppm+' ppm')+'</b>');
 s.bt.forEach(function(d){h.push('Bluetooth '+esc(d.name||d.mac)+' <b>'+(d.ago<0?'not heard yet':(d.t===null?'':d.t.toFixed(1)+' °C')+(d.h===null?'':', '+d.h.toFixed(0)+'% RH')+(d.batt>=0?' · battery '+d.batt+'%':''))+'</b> <span class="muted">'+(d.ago>=0?d.ago+' s ago':'')+'</span>')});
 $('sens').innerHTML=h.length?h.join('<br>'):'No sensors found. Water probes, the SHT-30 and the CO2 sensor are found by the pins on Setup.';
 $('co2row').className=s.co2?'':'hide';if(s.co2){$('asc').textContent=s.co2.asc?'on':'off';$('co2warm').textContent=s.co2.warm<180?'It has been measuring '+s.co2.warm+' s.':''}
 $('btrow').className=S.ble?'':'hide';
}
function settings(s){return JSON.stringify([s.towers,s.dusk,s.change,s.power,s.t.map(function(x){return [x.day,x.night,x.on,x.off,x.sched]})])}
function poll(){if(busy){setTimeout(poll,1500);return}
 F('/api/state',{},5000).then(function(r){return r.json()}).then(function(s){if(busy||Object.keys(q).length)return;var redraw=!S||settings(s)!=sig;S=s;T=Date.now();render(redraw);if(redraw){sig=settings(s);side()}}).catch(function(){if(pairT&&Date.now()-pairT<120000){var w=Math.round((Date.now()-pairT)/1000);$('clk').textContent='Pairing ('+w+' s)';$('plugmsg').textContent='Pairing: the controller is away talking to the plug ('+w+' s). It comes back by itself in about 10 to 30 seconds; this page reconnects without a refresh.'}else $('clk').textContent='Not connected to the controller. Are you on its Wi-Fi?'}).then(function(){setTimeout(poll,1500)})}
function side(){function v(id,val){var e=$(id);if(e!==document.activeElement)e.value=val}v('dusk',S.dusk);$('duskv').textContent=S.dusk;$('onv').textContent=Math.min(S.dusk+8,99);v('change',S.change);v('power',S.power)}
$('two').onchange=function(){send(0,'towers',this.checked?2:1)};
$('dusk').oninput=function(){$('duskv').textContent=this.value;$('onv').textContent=Math.min(+this.value+8,99);send(0,'dusk',this.value)};
['change','power'].forEach(function(k){$(k).onchange=function(){send(0,k,this.value)}});
var tOn=null,tOff=null;
function teach(){if(tOn!==null&&tOff!==null){var g=tOn-tOff;
 if(g<=-10){$('taught').textContent='The lights-on reading is lower than the lights-off one: set Bright light reads the other way on Setup, then teach it again.';return}
 if(g<16){$('taught').textContent='The two readings ('+tOff+'% and '+tOn+'%) are too close to tell apart: move the sensor where it sees the lights better.';return}
 var d=Math.max(2,Math.min(90,Math.round(tOff+(g-8)/2)));send(0,'dusk',d);$('taught').textContent='Set: dark below '+d+'%, light above '+Math.min(d+8,99)+'%.'}
 else $('taught').textContent='Got it. Press the other one when the lights change.'}
$('teachon').onclick=function(e){e.preventDefault();if(S&&S.light>=0){tOn=S.light;teach()}};
$('teachoff').onclick=function(e){e.preventDefault();if(S&&S.light>=0){tOff=S.light;teach()}};
function plugAct(b){post('/api/plug',b).then(function(r){$('plugmsg').textContent=r.result;$('found').innerHTML=''})}
function roleSel(){return '<select>'+ROLE.map(function(r,i){return '<option value="'+i+'">'+r+'</option>'}).join('')+'</select>'}
$('find').onclick=function(){$('plugmsg').textContent='Looking for plugs (a few seconds)...';$('found').innerHTML='';
 F('/api/plugs',{},20000).then(function(r){return r.json()}).then(function(f){var h='';
  f.hot.forEach(function(n){h+='<div class="plugrow"><span>'+(n.tas?'New plug ':'Open network ')+'<b>'+esc(n.ssid)+'</b> ('+n.rssi+' dBm)</span>'+roleSel()+'<button data-b="a=pair&ssid='+encodeURIComponent(n.ssid)+'">Pair</button></div>'});
  f.near.forEach(function(n){h+='<div class="plugrow"><span>On this network <b>'+n.mac+'</b>'+(n.role>=0?' ('+ROLE[n.role]+')':'')+'</span>'+roleSel()+'<button data-b="a=use&mac='+n.mac+'">Use</button></div>'});
  $('found').innerHTML=h;$('plugmsg').textContent=h?'Pick what each plug is for, then Pair (a new plug) or Use (one already on this network). Not sure which open network is the plug? Unplug it and Find again: the one that goes is the plug.':'No plugs found. A Tasmota plug waiting to be paired shows an open Wi-Fi network named tasmota- and some letters. Press its button 6 times quickly to put it in that mode.';
  [].forEach.call($('found').querySelectorAll('button'),function(b){b.onclick=function(){var sel=b.previousElementSibling,body=b.dataset.b+'&role='+sel.value;
   if(body.indexOf('a=pair&')==0){pairT=Date.now();$('found').innerHTML='';$('plugmsg').textContent='Pairing '+decodeURIComponent(body.split('ssid=')[1].split('&')[0])+' as '+ROLE[+sel.value]+'. The controller leaves the network for 10 to 30 seconds to talk to the plug; this page waits and reconnects by itself.';
    post('/api/plug',body).then(function(r){$('plugmsg').textContent=r.result}).catch(function(){})}
   else plugAct(body)}})
 }).catch(function(){$('plugmsg').textContent='The search did not finish. Try again.'})};
$('co2cal').onclick=function(){if(confirm('Is the CO2 sensor in fresh outdoor air, and has it been there 3 minutes?'))post('/api/co2','ppm=420').then(function(r){$('co2msg').textContent=r.result})};
function bt(b){post('/api/ble',b).then(function(r){var h='';
  r.heard.forEach(function(d){h+='<label class="chk"><input type="checkbox" value="'+d.mac+'"'+(r.chosen.indexOf(d.mac.toUpperCase())>=0?' checked':'')+'> '+esc((d.brand+' '+d.model+' '+d.name).trim()||d.mac)+' '+(d.t===null?'':d.t.toFixed(1)+' °C ')+(d.h===null?'':d.h.toFixed(0)+'% RH ')+'<span class="muted">'+d.mac+', '+d.rssi+' dBm</span></label>'});
  if(h&&!r.finding)h+='<button class="go" id="btkeep">Keep the ticked ones (up to 4)</button>';
  $('heard').innerHTML=h;$('btmsg').textContent=r.result||(r.finding?'Listening, '+r.left+' s left...':(h?'Tick the ones that belong to this controller.':'Nothing heard. Is the sensor close, with a battery in?'));
  if(r.finding)setTimeout(function(){bt('a=list')},3000);
  var k=$('btkeep');if(k)k.onclick=function(){var m=[].map.call($('heard').querySelectorAll('input:checked'),function(e){return e.value}).join(',');bt('a=use&macs='+encodeURIComponent(m))}})}
$('btfind').onclick=function(){bt('a=find')};
// The phone's time zone as a POSIX TZ string the board's clock understands, worked out
// from the phone's own offsets across this year (where daylight saving starts and ends).
function posixTZ(stdOnly){var y=new Date().getFullYear(),j=new Date(y,0,1).getTimezoneOffset(),u=new Date(y,6,1).getTimezoneOffset(),st=Math.max(j,u),dt=Math.min(j,u);
 function off(m){var s=m<0?'-':'',a=Math.abs(m);return s+(a/60|0)+(a%60?':'+('0'+a%60).slice(-2):'')}
 if(stdOnly||j==u)return 'LST'+off(st);
 function rule(to){var t0=Date.UTC(y,0,1),prev=new Date(t0).getTimezoneOffset();for(var h=1;h<24*370;h++){var t=t0+h*3600000,o=new Date(t).getTimezoneOffset();
   if(o!=prev){if(o==to){var w=new Date(t-prev*60000),day=w.getUTCDate(),dim=new Date(Date.UTC(w.getUTCFullYear(),w.getUTCMonth()+1,0)).getUTCDate(),wk=day+7>dim?5:Math.ceil(day/7);
     return 'M'+(w.getUTCMonth()+1)+'.'+wk+'.'+w.getUTCDay()+'/'+w.getUTCHours()}prev=o}}return ''}
 return 'LST'+off(st)+'LDT'+off(dt)+','+rule(dt)+','+rule(st)}
function sendClock(){var std=$('stdtime').checked;localStorage.setItem('oatStd',std?'1':'');
 post('/api/clock','tz='+encodeURIComponent(posixTZ(std))+'&epoch='+Math.floor(Date.now()/1000)).then(function(r){if(r.result)$('clkmsg').textContent=r.result})}
$('stdtime').checked=!!localStorage.getItem('oatStd');$('stdtime').onchange=sendClock;
document.title='Tower Controller';build();sendClock();poll();
</script>
)HTML";
