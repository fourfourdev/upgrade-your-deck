// Seite /test: beide Decks und ein paar Knöpfe, um den Player ohne Controller auszuprobieren.
// Die Knöpfe schicken dieselben Nachrichten wie ein DDJ-1000 (controllers/ddj-1000.txt) an /sim.
#pragma once
static const char TEST_PAGE[] = R"PAGE(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><title>Player test without a controller</title>
<style>
html,body{height:100%;margin:0}body{display:flex;flex-direction:column;background:#0b0d12;color:#f4f6fb;font:15px -apple-system,system-ui,sans-serif}
iframe{flex:1;border:0;width:100%;min-height:0}
#bar{display:grid;grid-template-columns:1fr auto 1fr;gap:14px;padding:12px;background:#151922}
.side{display:flex;flex-wrap:wrap;gap:8px;align-items:center}.side.r{justify-content:flex-end}
.lib{display:grid;grid-template-columns:auto auto auto;gap:8px;align-content:center}
button{background:#1e222c;color:inherit;border:1px solid #394050;border-radius:9px;padding:10px 14px;font:inherit;font-weight:600;touch-action:none;user-select:none}
button:active,button.on{background:#4da3ff;color:#0b0d12}.r button:active,.r button.on{background:#ffb13d;color:#0b0d12}
label{display:flex;align-items:center;gap:6px;color:#a0a8b8;font-size:13px}input{width:110px}
#msg{padding:6px 12px;color:#a0a8b8;font-size:13px;background:#151922}
</style></head><body>
<iframe src="/?deck=both" title="Decks"></iframe>
<div id="bar"><div class="side" data-d="0"></div>
<div class="lib"><button data-l="up">&#9650; Up</button><button data-l="down">&#9660; Down</button><button data-l="open">Open list</button><button data-l="back">Back</button><button data-l="view">Library</button></div>
<div class="side r" data-d="1"></div></div><div id="msg">Connecting &hellip;</div>
<script>
const post=(p,o)=>fetch(p,{method:'POST',body:JSON.stringify(o)}).catch(()=>{}),midi=(...m)=>post('/sim',{midi:m.join('')}),h=n=>n.toString(16).padStart(2,'0');
const knob=(d,n,v)=>{const x=Math.round(v*16383);return midi('b'+d+h(n)+h(x>>7),'b'+d+h(n+32)+h(x&127));};
document.querySelectorAll('.side').forEach(s=>{const d=+s.dataset.d;
  const b=(t,n,ch)=>{const e=document.createElement('button');e.textContent=t;const m=(ch||'9'+d)+n;e.onpointerdown=v=>{e.setPointerCapture(v.pointerId);midi(m+'7f');};e.onpointerup=e.onpointercancel=()=>midi(m+'00');s.append(e);return e;};
  b('LOAD '+(d+1),h(0x46+d),'96');b('CUE','0c');s.play=b('PLAY','0b');b('SYNC','58');s.loop=b('4 BEAT LOOP','14');
  const r=(t,n,v)=>{const l=document.createElement('label'),i=document.createElement('input');Object.assign(i,{type:'range',min:0,max:1,step:.001,value:v});i.oninput=()=>knob(d,n,+i.value);i.ondblclick=()=>{i.value=v;knob(d,n,v);};l.append(t,i);s.append(l);};
  r('Tempo',0,.5);r('Volume',0x13,1);});
const L={up:()=>post('/lib',{kind:'turn',val:-1}),down:()=>post('/lib',{kind:'turn',val:1}),open:()=>post('/lib',{kind:'load',val:1}),back:()=>post('/lib',{kind:'back',val:0}),view:()=>post('/lib',{kind:'view',val:0})};
document.querySelectorAll('[data-l]').forEach(b=>b.onclick=()=>L[b.dataset.l]());
new EventSource('/events').onmessage=e=>{const s=JSON.parse(e.data);document.querySelectorAll('.side').forEach(x=>{const d=+x.dataset.d;x.play.classList.toggle('on',!!s.decks[d].playing);x.loop.classList.toggle('on',!!(s.decks_usb[d]||{}).loop);});};
const look=async()=>{let t='The player is not running.';try{const s=await(await fetch('/status')).json();t=(s.tracks?s.tracks+' tracks on the stick':'No rekordbox stick found yet')+' · Sound: '+s.audio+' · Dropouts: '+s.late+(s.hand?'':' · A controller is connected, use its buttons');}catch{}document.getElementById('msg').textContent=t;};look();setInterval(look,2000);
</script></body></html>)PAGE";
