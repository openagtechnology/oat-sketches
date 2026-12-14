// SPDX-FileCopyrightText: 2026 Open Agriculture Technology Collective
// SPDX-License-Identifier: Apache-2.0
// The Night Eyes control page, served at "/" inside the core's page shell.
//
// It lives in a header on purpose: the Arduino builder scans the .ino for
// functions to prototype, and it reads the JavaScript inside a raw string as C,
// emitting nonsense like "function $(i);" above the sketch.
#pragma once
#include <Arduino.h>

static const char EYES_PAGE[] PROGMEM = R"HTML(
<style>
.seg{display:flex;gap:.35rem;margin:.3rem 0}.seg button{flex:1;padding:.65rem;border-radius:8px;border:1px solid #344743;background:#0f1413;color:#e7efe9;font-size:.95rem;cursor:pointer}
.seg button.on{background:#2e7d54;border-color:#2e7d54}
.grid{display:grid;grid-template-columns:repeat(2,1fr);gap:.5rem}
.tile{display:flex;flex-direction:column;justify-content:flex-start;padding:.6rem;border-radius:8px;border:1px solid #344743;background:#0f1413;cursor:pointer;text-align:left;color:#e7efe9;font:inherit}
.tile.on{border-color:#7fd0a0;box-shadow:0 0 0 1px #7fd0a0 inset}
.eyes{display:flex;gap:.5rem;margin-bottom:.35rem}.eyes i{width:.75rem;height:.75rem;border-radius:50%;display:block}
.tile b{display:block;font-size:.9rem}.tile span{font-size:.7rem;color:#8fb39a}
.act{display:grid;grid-template-columns:repeat(3,1fr);gap:.4rem}
.act button{padding:.85rem .2rem;border-radius:8px;border:1px solid #344743;background:#1d2b29;color:#e7efe9;font-size:.95rem;cursor:pointer}
.act button:active{background:#2e7d54}
.state{font-size:1rem;margin:.1rem 0 .5rem;color:#e7efe9}
.dot{display:inline-block;width:.6rem;height:.6rem;border-radius:50%;margin-right:.4rem;background:#344743;vertical-align:middle}
.dot.live{background:#e0701a;box-shadow:0 0 8px #e0701a}
input[type=range]{padding:0;accent-color:#2e7d54}input[type=color]{height:2.4rem;padding:.15rem}
.n{font-size:1.8rem;color:#bfe3c8;font-weight:600}
.times{font-size:.78rem;color:#9fb8a6;margin-top:.3rem;line-height:1.5}
.chk{display:flex;gap:.5rem;align-items:center;font-size:.85rem;color:#e7efe9;margin:.6rem 0 .1rem}.chk input{width:auto}
.hide{display:none}
</style>
<h1>Night Eyes</h1>
<div class="state"><span class="dot" id="dot"></span><span id="why">Connecting&hellip;</span></div>
<div class="seg" id="master"><button data-v="0">Auto</button><button data-v="1">On</button><button data-v="2">Off</button></div>
<div class="muted">Auto follows When and Motion below. On ignores them, which is handy for testing in daylight.</div>
<div class="muted bad" id="note"></div>

<h2>Scare now</h2>
<div class="act">
<button data-a="blink">Blink</button><button data-a="wink">Wink</button><button data-a="vanish">Vanish</button>
<button data-a="flare">Flare</button><button data-a="motion">Pretend motion</button><button data-a="test">Color check</button>
</div>
<div class="muted" id="acted">&nbsp;</div>

<h2>Who&rsquo;s watching</h2>
<div class="grid" id="chars"></div>
<div id="custom" class="hide">
<div class="row"><div><label>Color</label><input type="color" id="color"></div>
<div><label>Mood</label><select id="mood"></select></div></div>
<label>Blink rate <span id="blinkv"></span></label><input type="range" id="blink" min="0" max="10">
</div>
<label>Brightness <span id="brightv"></span>%</label><input type="range" id="bright" min="5" max="100">
<label class="chk"><input type="checkbox" id="vanish"> Vanish now and then, and come back</label>

<h2>When</h2>
<select id="sched"><option value="0">Always</option><option value="1">Dusk to dawn</option><option value="2">From dusk for a few hours</option></select>
<div id="hoursrow"><label>Hours after dusk: <span id="hoursv"></span></label><input type="range" id="hours" min="1" max="12"></div>
<div id="duskrow"><label>Dusk is when the light falls below <span id="duskv"></span>%</label><input type="range" id="dusk" min="1" max="90">
<div class="muted">Light now: <b id="lightnow">&ndash;</b> &middot; <a href="#" id="usenow">It&rsquo;s dusk now, use this light</a></div></div>
<div class="muted" id="noldr"></div>

<h2>Motion</h2>
<select id="motion"><option value="0">Ignore the motion sensor</option><option value="1">Count visitors only</option><option value="2">Stay dark until someone comes</option></select>
<div id="wakerow"><label>Stay open after the last motion: <span id="holdv"></span> s</label><input type="range" id="hold" min="5" max="300" step="5">
<label class="chk"><input type="checkbox" id="stare"> Stare harder the longer they stay</label></div>
<div class="muted" id="pirstate"></div>

<h2>Visitors</h2>
<div><span class="n" id="vt">0</span> <span id="vtl">tonight</span> &middot; <span id="vall">0</span> since <span id="vsince"></span></div>
<div class="times" id="vtimes"></div>
<div class="muted">A visitor is motion after 30 quiet seconds. <a href="#" id="vreset">Reset the count</a></div>

<p class="muted" style="text-align:center;margin-top:1.2rem"><a href="/setup">Setup</a> &middot; <a href="/status">Status</a> &middot; fw <span id="fw"></span></p>
<script>
var S=null,T=0,busy=0,q={},qt=0,sig='';
function $(i){return document.getElementById(i)}
function post(u,b){return fetch(u,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:b||''}).then(function(r){return r.json()})}
function send(k,v){q[k]=v;clearTimeout(qt);qt=setTimeout(flush,150)}
function flush(){var b=Object.keys(q).map(function(k){return k+'='+encodeURIComponent(q[k])}).join('&');q={};busy++;
 post('/api/set',b).then(function(s){busy--;S=s;T=Date.now();render(1)}).catch(function(){busy--})}
function clock(ms){var d=new Date(T-(S.live.up-ms));return d.toLocaleTimeString([],{hour:'numeric',minute:'2-digit'})}
function render(all){
 var L=S.live;$('why').textContent=L.why;$('dot').className='dot'+(L.active?' live':'');$('note').textContent=L.note;
 $('fw').textContent=S.fw;
 $('lightnow').textContent=L.light<0?'reading':L.light+'%';
 $('noldr').textContent=L.ldr?'':'No light sensor is set, so the eyes keep to Always (set a pin on Setup).';
 $('duskrow').className=(S.sched>0&&L.ldr)?'':'hide';$('hoursrow').className=S.sched==2?'':'hide';
 $('wakerow').className=S.motion==2?'':'hide';
 $('pirstate').textContent=!L.pir?'No motion sensor is set (Setup).':(S.motion==0?'':(L.warm?'Motion sensor warming up.':(L.moving?'Motion right now.':'Quiet.')));
 $('vt').textContent=L.ldr?L.tonight:L.total;$('vall').textContent=L.total;
 $('vtl').textContent=!L.ldr?'visitors':(L.dusk_at===null?'tonight':(L.dusk_boot?'tonight (since power-on at '+clock(L.dusk_at)+', already dark)':'since dusk at '+clock(L.dusk_at)));
 $('vsince').textContent=L.since?clock(L.since):'power-on';
 $('vtimes').textContent=L.times.length?L.times.slice(0,20).map(clock).join(' · '):'Nobody yet.';
 if(!all)return;
 [].forEach.call($('master').children,function(b){b.className=(b.dataset.v==S.master)?'on':''});
 var g=$('chars');if(!g.children.length){S.chars.forEach(function(c,i){var t=document.createElement('button');t.className='tile';t.dataset.i=i;
   var col=i==S.chars.length-1?'conic-gradient(red,yellow,lime,cyan,blue,magenta,red)':c.c;
   t.innerHTML='<div class="eyes"><i style="background:'+col+';box-shadow:0 0 6px '+c.c+'"></i><i style="background:'+col+';box-shadow:0 0 6px '+c.c+'"></i></div><b>'+c.n+'</b><span>'+c.d+'</span>';
   t.onclick=function(){send('char',i);};g.appendChild(t)});
  S.moods.forEach(function(m,i){var o=document.createElement('option');o.value=i;o.textContent=m;$('mood').appendChild(o)});}
 [].forEach.call(g.children,function(t){t.className='tile'+(t.dataset.i==S.char?' on':'')});
 $('custom').className=(S.char==S.chars.length-1)?'':'hide';
 function v(id,val){var e=$(id);if(e!==document.activeElement)e.value=val}
 function c(id,val){var e=$(id);if(e!==document.activeElement)e.checked=val}
 v('color',S.color);v('mood',S.mood);v('blink',S.blink);$('blinkv').textContent=S.blink==0?'never':S.blink+' of 10';
 v('bright',S.bright);$('brightv').textContent=S.bright;c('vanish',!!S.vanish);
 v('sched',S.sched);v('hours',S.hours);$('hoursv').textContent=S.hours;
 v('dusk',S.dusk);$('duskv').textContent=S.dusk;
 v('motion',S.motion);v('hold',S.hold);$('holdv').textContent=S.hold;c('stare',!!S.stare);
 sig=settings(S);
}
// The settings part of the state, so a poll can tell when another phone (or the
// USB console) changed something and redraw the controls to match.
function settings(s){return [s.master,s.char,s.color,s.mood,s.bright,s.blink,s.sched,s.hours,s.motion,s.stare,s.hold,s.vanish,s.dusk].join(',')}
function poll(){if(busy){setTimeout(poll,1500);return}
 fetch('/api/state').then(function(r){return r.json()}).then(function(s){if(busy||Object.keys(q).length)return;var redraw=!S||settings(s)!=sig;S=s;T=Date.now();render(redraw)}).catch(function(){$('why').textContent='Not connected to the eyes. Are you on their Wi-Fi?'}).then(function(){setTimeout(poll,1500)})}
[].forEach.call($('master').children,function(b){b.onclick=function(){send('master',b.dataset.v)}});
document.querySelectorAll('.act button').forEach(function(b){b.onclick=function(){post('/api/do','a='+b.dataset.a).then(function(r){
 $('acted').textContent=b.dataset.a=='test'?'Both eyes should glow RED for 3 seconds. Green instead? Set Color order to grb on Setup.':(r.result=='ok'?' ':r.result)})}});
[['bright','brightv'],['blink','blinkv'],['hours','hoursv'],['dusk','duskv'],['hold','holdv']].forEach(function(p){
 $(p[0]).oninput=function(){$(p[1]).textContent=this.value;send(p[0],this.value)}});
$('color').oninput=function(){send('color',this.value)};
['mood','sched','motion'].forEach(function(k){$(k).onchange=function(){send(k,this.value)}});
['vanish','stare'].forEach(function(k){$(k).onchange=function(){send(k,this.checked?1:0)}});
$('usenow').onclick=function(e){e.preventDefault();if(S&&S.live.light>=0)send('dusk',Math.min(95,S.live.light+3))};
$('vreset').onclick=function(e){e.preventDefault();if(confirm('Reset the visitor count?'))post('/api/visitors/reset').then(function(s){S=s;T=Date.now();render(0)})};
document.title='Night Eyes';poll();
</script>
)HTML";
