// SPDX-FileCopyrightText: 2026 Open Agriculture Technology Collective
// SPDX-License-Identifier: Apache-2.0
// The OAT Cycle Timer control page, served at "/" inside the core's page shell.
//
// It lives in a header on purpose: the Arduino builder scans the .ino for
// functions to prototype, and it reads the JavaScript inside a raw string as C,
// emitting nonsense like "function $(i);" above the sketch.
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
.pump{font-size:1.6rem;font-weight:600;color:#bfe3c8;margin:.2rem 0}
.dot{display:inline-block;width:.7rem;height:.7rem;border-radius:50%;margin-right:.45rem;background:#344743;vertical-align:middle}
.dot.live{background:#3fb6e0;box-shadow:0 0 8px #3fb6e0}
.hms{display:grid;grid-template-columns:repeat(3,1fr);gap:.4rem}.hms label{margin-top:0}
.hms input{text-align:center}
.pair{display:grid;grid-template-columns:auto 1fr;gap:.2rem .6rem;align-items:center;font-size:.85rem;color:#9fb8a6}
.row2{display:grid;grid-template-columns:2fr 1fr;gap:.4rem;align-items:end}
input[type=range]{padding:0;accent-color:#2e7d54}
.log{font-size:.8rem;color:#9fb8a6;line-height:1.6;margin-top:.3rem}.log b{color:#e7efe9;font-weight:500}
.wire{font-size:.85rem;color:#e7efe9;margin-top:.4rem}
.hide{display:none}
.plugrow{display:grid;grid-template-columns:1fr auto;gap:.4rem;align-items:center;margin:.35rem 0;font-size:.9rem}.plugrow button{padding:.55rem .8rem;border-radius:8px;border:1px solid #344743;background:#1d2b29;color:#e7efe9;cursor:pointer}
</style>
<h1>Cycle Timer</h1>
<div class="pump"><span class="dot" id="dot"></span><span id="pump">&hellip;</span></div>
<div class="state" id="why">Connecting&hellip;</div>
<div class="act"><button data-a="run">Water now</button><button data-a="stop">Stop watering</button><button data-a="check">Check the wiring</button></div>
<div class="row2"><div><label>Pause for a reservoir change</label><select id="pmin"><option value="15">15 minutes</option><option value="30" selected>30 minutes</option><option value="60">1 hour</option><option value="120">2 hours</option><option value="240">4 hours</option></select></div>
<button class="go" id="pause">Pause</button></div>
<div class="muted" id="acted">&nbsp;</div>
<div class="muted bad" id="note"></div>

<h2>While the lights are on</h2>
<div class="seg" id="dm"><button data-v="0">Cycle</button><button data-v="1">Always on</button><button data-v="2">Off</button></div>
<div id="dcyc"><label>Water for</label>
<div class="hms"><div><input type="number" inputmode="numeric" min="0" max="12" id="drun_h"><span class="muted">hours</span></div><div><input type="number" inputmode="numeric" min="0" max="59" id="drun_m"><span class="muted">minutes</span></div><div><input type="number" inputmode="numeric" min="0" max="59" id="drun_s"><span class="muted">seconds</span></div></div>
<label>Then rest for</label>
<div class="hms"><div><input type="number" inputmode="numeric" min="0" max="12" id="drest_h"><span class="muted">hours</span></div><div><input type="number" inputmode="numeric" min="0" max="59" id="drest_m"><span class="muted">minutes</span></div><div><input type="number" inputmode="numeric" min="0" max="59" id="drest_s"><span class="muted">seconds</span></div></div></div>

<h2>While the lights are off</h2>
<div class="seg" id="nm"><button data-v="0">Cycle</button><button data-v="1">Always on</button><button data-v="2">Off</button></div>
<div id="ncyc"><label>Water for</label>
<div class="hms"><div><input type="number" inputmode="numeric" min="0" max="12" id="nrun_h"><span class="muted">hours</span></div><div><input type="number" inputmode="numeric" min="0" max="59" id="nrun_m"><span class="muted">minutes</span></div><div><input type="number" inputmode="numeric" min="0" max="59" id="nrun_s"><span class="muted">seconds</span></div></div>
<label>Then rest for</label>
<div class="hms"><div><input type="number" inputmode="numeric" min="0" max="12" id="nrest_h"><span class="muted">hours</span></div><div><input type="number" inputmode="numeric" min="0" max="59" id="nrest_m"><span class="muted">minutes</span></div><div><input type="number" inputmode="numeric" min="0" max="59" id="nrest_s"><span class="muted">seconds</span></div></div></div>
<div class="muted">Waterings 1 second to 12 hours, rests 5 seconds to 12 hours. A change applies at once.</div>
<div class="muted bad" id="terr"></div>

<h2>Lights on or off</h2>
<div id="ldrrow">
<div class="pair"><span>Light now</span><b id="lightnow">&ndash;</b><span>The timer says</span><b id="daynight">&ndash;</b></div>
<label>Lights count as off below <span id="duskv"></span>% and on again above <span id="onv"></span>%</label><input type="range" id="dusk" min="2" max="90">
<div class="muted">Or teach it: <a href="#" id="teachon">The lights are on now</a> &middot; <a href="#" id="teachoff">The lights are off now</a>. <span id="taught"></span></div>
<div class="muted">A change has to last 30 seconds before the timer believes it, so a flashlight or an opened door changes nothing.</div>
<div class="muted bad" id="stuck"></div>
</div>
<div class="muted" id="noldr"></div>
<label>When the lights change</label>
<select id="change"><option value="0">Start the new pattern now, with a watering</option><option value="1">Finish the watering or rest under way first (Always on and Off switch at once)</option></select>
<label>When the power comes back</label>
<select id="power"><option value="0">Water first, then carry on</option><option value="1">Rest first, then carry on</option></select>

<h2>Smart plug</h2>
<div class="muted">Optional. The pump can plug into a Tasmota smart plug instead of, or as well as, the relay: the plug joins this timer's own Wi-Fi and follows it.</div>
<div class="state" id="plugst">No plug.</div>
<div id="plugset" class="hide">
<label>If the timer stops talking to the plug, the pump</label>
<div class="seg" id="pf"><button data-v="1">Keeps running</button><button data-v="0">Stops</button></div>
<div class="muted" id="pfwhy"></div>
<div class="muted">If the plug itself fails, the pump stops, whichever you choose. Only the relay wired to NC keeps a pump running through every failure.</div>
</div>
<div class="row2"><div class="muted" id="plugmsg">&nbsp;</div><button class="go" id="find">Find plugs</button></div>
<div id="found"></div>
<div class="muted"><a href="#" id="forget" class="hide">Forget this plug</a></div>

<h2>What it did</h2>
<div><b id="runs">0</b> waterings, <b id="runsecs">0:00</b> of pump time since power-up.</div>
<div class="log" id="log"></div>
<div class="wire" id="wire"></div>

<p class="muted" style="text-align:center;margin-top:1.2rem"><a href="/setup">Setup</a> &middot; <a href="/status">Status</a> &middot; fw <span id="fw"></span></p>
<script>
var S=null,T=0,busy=0,q={},qt=0,sig='';
var EV=['Powered up','Watered','Lights on','Lights off','Paused','Resumed','A step ran long and was ended','Settings changed','Plug paired','Plug off the network','Plug back','Plug was in the wrong state and was put right','Plug forgotten'];
function $(i){return document.getElementById(i)}
function post(u,b){return fetch(u,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:b||''}).then(function(r){return r.json()})}
function send(k,v){q[k]=v;clearTimeout(qt);qt=setTimeout(flush,250)}
function flush(){var b=Object.keys(q).map(function(k){return k+'='+encodeURIComponent(q[k])}).join('&');q={};busy++;
 post('/api/set',b).then(function(s){busy--;S=s;T=Date.now();render(1)}).catch(function(){busy--})}
function clock(ms){var a=S.live.up-ms;if(a<0)a+=4294967296;var d=new Date(T-a);return d.toLocaleTimeString([],{hour:'numeric',minute:'2-digit'})}
function hms(s){var h=Math.floor(s/3600),m=Math.floor(s/60)%60,x=s%60;return (h?h+':'+(m<10?'0':''):'')+m+':'+(x<10?'0':'')+x}
function fill(k,s){var e;[['h',Math.floor(s/3600)],['m',Math.floor(s/60)%60],['s',s%60]].forEach(function(p){e=$(k+'_'+p[0]);if(e!==document.activeElement)e.value=p[1]})}
function read(k){return (+$(k+'_h').value||0)*3600+(+$(k+'_m').value||0)*60+(+$(k+'_s').value||0)}
function render(all){
 var L=S.live;$('fw').textContent=S.fw;$('note').textContent=L.note;
 $('pump').textContent=L.pump?'Pump on':'Pump off';$('dot').className='dot'+(L.pump?' live':'');$('why').textContent=L.why;
 $('pause').textContent=L.phase==4?'Resume now':'Pause';
 $('lightnow').textContent=L.light<0?'reading':L.light+'%';$('daynight').textContent=L.light<0?'reading':(L.night?'lights off':'lights on');
 $('ldrrow').className=L.ldr?'':'hide';
 $('noldr').textContent=L.ldr?'':'No light sensor is set, so the timer runs the lights-on pattern all the time (set a pin on Setup).';
 $('stuck').textContent=L.stuck?'The lights have not changed for over a day (the light read '+L.lo+' to '+L.hi+'%, and must go below '+S.dusk+'% and back above '+Math.min(S.dusk+8,99)+'% to count). Is the sensor unplugged, can it see the lights, or is the switch point outside that range? The timer keeps running the pattern it is on.':'';
 $('runs').textContent=L.runs;$('runsecs').textContent=hms(L.runsecs);
 $('log').innerHTML=L.log.length?L.log.slice(0,20).map(function(e){var t=EV[e[1]]||'?';
   if(e[1]==1)t+=' '+hms(e[2]);if(e[1]==4)t+=' for '+e[2]+' min';return '<b>'+clock(e[0])+'</b> '+t}).join('<br>'):'Nothing yet.';
 $('wire').textContent='If the board fails or loses power, the pump '+(L.nc?'keeps running (wired to NC).':'stops (wired to NO).')+' Set on Setup; check it with Check the wiring.'+(S.plug.have?' On the smart plug, it '+(S.plug.failon?'keeps running':'stops')+' about two minutes after the timer goes quiet.':'');
 var P=S.plug;$('plugset').className=P.have?'':'hide';$('forget').className=P.have?'':'hide';
 $('plugst').textContent=!P.have?'No plug.':'Plug '+P.mac+(P.up?' \u00b7 answering'+(P.ago>=0?', '+P.ago+' s ago':''):' \u00b7 not answering')+(P.have&&!P.set&&P.up?' \u00b7 sending its settings':'')+(P.note?' \u00b7 '+P.note:'');
 [].forEach.call($('pf').children,function(b){b.className=(b.dataset.v==(P.failon?1:0))?'on':''});
 $('pfwhy').textContent=P.failon?'The plug turns the pump on by itself after about two minutes of silence, and after a power cut. Towers, NFT, aeroponics.':'The plug turns the pump off by itself after about two minutes of silence or a power cut, and never lets one watering run longer than your longest one plus two minutes. Anything that can overfill.';
 if(P.msg)$('plugmsg').textContent=P.msg;
 if(!all)return;
 ['dm','nm'].forEach(function(k){var m=k=='dm'?S.day.m:S.night.m;[].forEach.call($(k).children,function(b){b.className=(b.dataset.v==m)?'on':''});
  $(k=='dm'?'dcyc':'ncyc').className=m==0?'':'hide'});
 fill('drun',S.day.run);fill('drest',S.day.rest);fill('nrun',S.night.run);fill('nrest',S.night.rest);
 function v(id,val){var e=$(id);if(e!==document.activeElement)e.value=val}
 v('dusk',S.dusk);$('duskv').textContent=S.dusk;$('onv').textContent=Math.min(S.dusk+8,99);v('change',S.change);v('power',S.power);
 sig=settings(S);
}
function settings(s){return [s.day.m,s.day.run,s.day.rest,s.night.m,s.night.run,s.night.rest,s.dusk,s.change,s.power].join(',')}
function poll(){if(busy){setTimeout(poll,1500);return}
 fetch('/api/state').then(function(r){return r.json()}).then(function(s){if(busy||Object.keys(q).length)return;var redraw=!S||settings(s)!=sig;S=s;T=Date.now();render(redraw)}).catch(function(){$('why').textContent='Not connected to the timer. Are you on its Wi-Fi?'}).then(function(){setTimeout(poll,1500)})}
['dm','nm'].forEach(function(k){[].forEach.call($(k).children,function(b){b.onclick=function(){send(k,b.dataset.v)}})});
['drun','drest','nrun','nrest'].forEach(function(k){['h','m','s'].forEach(function(u){$(k+'_'+u).onchange=function(){
 var s=read(k),run=k.indexOf('run')>0,lo=run?1:5;
 if(s<lo||s>43200){$('terr').textContent=(run?'A watering':'A rest')+' must be '+(run?'1 second':'5 seconds')+' to 12 hours.';return}
 $('terr').textContent='';send(k,s)}})});
$('dusk').oninput=function(){$('duskv').textContent=this.value;$('onv').textContent=Math.min(+this.value+8,99);send('dusk',this.value)};
['change','power'].forEach(function(k){$(k).onchange=function(){send(k,this.value)}});
var tOn=null,tOff=null;
// The timer needs the light to go below the switch point for "off" and 8 points above
// it for "on", so the switch point sits with an equal margin on both sides of that band.
function teach(){if(tOn!==null&&tOff!==null){var g=tOn-tOff;
 if(g<=-10){$('taught').textContent='The lights-on reading is lower than the lights-off one: set Bright light reads the other way on Setup, then teach it again.';return}
 if(g<16){$('taught').textContent='The two readings ('+tOff+'% and '+tOn+'%) are too close to tell apart: move the sensor where it sees the lights better.';return}
 var d=Math.max(2,Math.min(90,Math.round(tOff+(g-8)/2)));send('dusk',d);$('taught').textContent='Set: off below '+d+'%, on above '+Math.min(d+8,99)+'%.'}
 else $('taught').textContent='Got it. Press the other one when the lights change.'}
$('teachon').onclick=function(e){e.preventDefault();if(S&&S.live.light>=0){tOn=S.live.light;teach()}};
$('teachoff').onclick=function(e){e.preventDefault();if(S&&S.live.light>=0){tOff=S.live.light;teach()}};
document.querySelectorAll('.act button').forEach(function(b){b.onclick=function(){post('/api/do','a='+b.dataset.a).then(function(r){$('acted').textContent=r.result})}});
$('pause').onclick=function(){var a=(S&&S.live.phase==4)?'resume':'pause';post('/api/do','a='+a+'&m='+$('pmin').value).then(function(r){$('acted').textContent=r.result})};
[].forEach.call($('pf').children,function(b){b.onclick=function(){post('/api/plug','a=fail&v='+b.dataset.v).then(function(r){$('plugmsg').textContent=r.result})}});
function plugAct(b){post('/api/plug',b).then(function(r){$('plugmsg').textContent=r.result;$('found').innerHTML=''})}
$('find').onclick=function(){$('plugmsg').textContent='Looking for plugs (a few seconds)...';$('found').innerHTML='';
 fetch('/api/plugs').then(function(r){return r.json()}).then(function(f){var h='';
  f.hot.forEach(function(n){var e=document.createElement('b');e.textContent=n.ssid;h+='<div class="plugrow"><span>'+(n.tas?'New plug ':'Open network ')+e.outerHTML+' ('+n.rssi+' dBm)</span><button data-b="a=pair&ssid='+encodeURIComponent(n.ssid)+'">Pair</button></div>'});
  f.near.forEach(function(n){h+='<div class="plugrow"><span>Plug on this network <b>'+n.mac+'</b></span><button data-b="a=use&mac='+n.mac+'">Use</button></div>'});
  $('found').innerHTML=h;$('plugmsg').textContent=h?'Pair a new plug, or use one already on this network. Not sure which open network is the plug? Unplug it and Find again: the one that goes is the plug.':'No plugs found. A Tasmota plug waiting to be paired shows an open Wi-Fi network named tasmota- and some letters. Press its button 6 times quickly to put it in that mode.';
  [].forEach.call($('found').querySelectorAll('button'),function(b){b.onclick=function(){plugAct(b.dataset.b)}})
 }).catch(function(){$('plugmsg').textContent='The search did not finish. Try again.'})};
$('forget').onclick=function(e){e.preventDefault();if(confirm('Forget this plug? It keeps its last settings until it is paired again.'))plugAct('a=forget')};
document.title='Cycle Timer';poll();
</script>
)HTML";
