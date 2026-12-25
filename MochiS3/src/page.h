#pragma once
// The page MOCHI shows on a phone (served by game.h).
static const char GAME_PAGE[] PROGMEM = R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>MOCHI</title>
<style>
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
body{margin:0 auto;max-width:520px;padding:0 12px 24px;font-family:-apple-system,system-ui,sans-serif;background:#efe7d6;color:#1e1b18;text-align:center;touch-action:manipulation}
h1{margin:16px 0 4px;font-size:28px}button{font-family:inherit;cursor:pointer}
.tabs{display:grid;grid-template-columns:repeat(3,1fr);gap:6px;margin:12px 0}
.tabs button{border:0;border-radius:14px;padding:12px 2px;min-height:48px;font-size:15px;font-weight:700;background:#ddd2bd;color:#1e1b18}
.tabs button.on{background:#1c1c1e;color:#fff}
.card{background:#fffdf8;border-radius:22px;padding:14px;box-shadow:0 8px 24px #0001}
.big{font-size:20px;font-weight:800;min-height:28px;margin:8px 0}.score{font-size:17px;color:#6b6155}
.hands{display:flex;gap:10px;justify-content:center}.hands button{font-size:42px;width:min(92px,26vw);height:min(92px,26vw);border-radius:22px;border:0;background:#1c1c1e}
.board{display:grid;grid-template-columns:repeat(3,min(92px,26vw));gap:8px;justify-content:center;margin:12px auto}
.board button{width:100%;aspect-ratio:1;font-size:52px;font-weight:900;border:0;border-radius:18px;background:#1c1c1e;color:#fff}
.board button.o{color:#ff8a3d}
.small{border:0;border-radius:12px;padding:12px 16px;min-height:44px;font-size:16px;font-weight:700;background:#c2500e;color:#fff;margin:6px 3px}
.alt{background:#ddd2bd;color:#1e1b18}
select{font-size:16px;font-weight:700;padding:11px;min-height:44px;border-radius:12px;border:0;background:#ddd2bd;color:#1e1b18;margin:6px 3px}
.chess{display:grid;grid-template-columns:repeat(8,1fr);border-radius:12px;overflow:hidden;margin:10px 0;user-select:none;-webkit-user-select:none}
.chess button{border:0;padding:0;aspect-ratio:1;font-size:min(9.5vw,46px);line-height:1;background:#e8c79a;position:relative}
.chess button.d{background:#a8703f}.chess .w{color:#fff;text-shadow:0 0 2px #000,0 0 2px #000,0 1px 1px #000}.chess .k{color:#17120e}
.chess button.last{box-shadow:inset 0 0 0 4px #f5d547}.chess button.sel{box-shadow:inset 0 0 0 4px #1f7a4d}
.chess button.to:after{content:"";position:absolute;inset:36%;border-radius:50%;background:#1f7a4dcc}
.chess button.to.x:after{inset:6%;background:none;border:4px solid #1f7a4d}
#live{width:100%;aspect-ratio:4/3;object-fit:contain;border-radius:14px;background:#1c1c1e;display:block}
.time{font-size:64px;font-weight:800;font-variant-numeric:tabular-nums;margin:6px 0}
.hide{display:none}
#say{display:flex;align-items:center;justify-content:center;gap:10px;min-height:56px;margin:10px 0;padding:8px 14px;border-radius:18px;background:#1c1c1e;color:#fff;font-size:17px;font-weight:700}
#say span{font-size:30px}#say.pop span{animation:pop .5s}@keyframes pop{40%{transform:scale(1.5) rotate(-12deg)}}
@media(prefers-reduced-motion:reduce){#say.pop span{animation:none}}
</style></head><body>
<h1>Play with MOCHI</h1>
<div class="tabs"><button onclick="tab(0)">Chess</button><button onclick="tab(1)">Tic-tac-toe</button><button onclick="tab(2)">Rock Paper</button><button onclick="tab(3)">Camera</button><button onclick="tab(4)">Focus</button><button onclick="tab(5)">Dance</button></div>
<div id="say" aria-live="polite"><span aria-hidden="true">🤖</span><b>Pick a game!</b></div>
<div class="card"><div class="big" id="ct" aria-live="polite">Loading</div><div class="chess" id="cb"></div>
<select id="lv" aria-label="Level"><option value="1">Easy</option><option value="2" selected>Medium</option><option value="3">Hard</option></select>
<button class="small" onclick="cnew('w')">New game as white</button><button class="small" onclick="cnew('b')">As black</button><button class="small alt" onclick="cget('/chess/undo')">Take back</button></div>
<div class="card"><div class="big" id="tr">You are X. Your turn!</div><div class="board" id="b"></div>
<button class="small" onclick="tnew('you')">New game (you start)</button><button class="small" onclick="tnew('mochi')">MOCHI starts</button></div>
<div class="card"><div class="score" id="rs">You 0 : 0 MOCHI · first to 3</div><div class="big" id="rr">Pick one!</div>
<div class="hands"><button aria-label="Rock" onclick="rps('rock')">✊</button><button aria-label="Paper" onclick="rps('paper')">✋</button><button aria-label="Scissors" onclick="rps('scissors')">✌️</button></div>
<button class="small" onclick="get('/rps/reset').then(showR)">New match</button></div>
<div class="card"><img id="live" alt="MOCHI's camera view"><div class="big" id="lt">Camera is off</div>
<button class="small" id="lb" onclick="live(!on)">Start live view</button><div class="score">Stops by itself after 5 minutes.</div></div>
<div class="card"><div class="big" id="ft" aria-live="polite">Study with MOCHI</div><div class="time" id="fl">25:00</div>
<div id="fs"><select id="fm" aria-label="Study time"><option value="15">Study 15 min</option><option value="25" selected>Study 25 min</option><option value="45">Study 45 min</option><option value="60">Study 60 min</option></select>
<select id="fb" aria-label="Break time"><option value="5" selected>Break 5 min</option><option value="10">Break 10 min</option><option value="15">Break 15 min</option></select>
<select id="fr" aria-label="Rounds"><option value="1">1 round</option><option value="2">2 rounds</option><option value="4" selected>4 rounds</option></select></div>
<button class="small" id="fg" onclick="fgo()">Start studying</button><div class="score">MOCHI stays quiet while you study and calls you for each break.</div></div>
<div class="card"><div class="big" id="dt" aria-live="polite">MOCHI is resting</div><div class="time" id="db">♪</div>
<button class="small" id="dg" onclick="dgo()">Start dancing</button><div class="score">Play a song near MOCHI, not too quiet. It needs about 5 seconds to find the beat.</div></div>
<script>
const $=i=>document.getElementById(i),E={rock:'✊',paper:'✋',scissors:'✌️'},cards=document.querySelectorAll('.card'),tabs=document.querySelectorAll('.tabs button');
let busy=0,cur=0;
const F={happy:'😊',excited:'🤩',sad:'😢',angry:'😠',surprised:'😲',curious:'🧐',confused:'😕',thinking:'🤔',love:'😏',crying:'😭',laughing:'😂',sulky:'😤',yawn:'🥱'};let said='';
function feel(j){if(!j.say)return j;const e=$('say'),k=j.mood+j.say;e.firstChild.textContent=F[j.mood]||'🤖';e.lastChild.textContent=j.say;if(k!=said){e.className='';void e.offsetWidth;e.className='pop'}said=k;return j}
function get(u){return fetch(u,{cache:'no-store'}).then(r=>r.json()).then(feel)}
function tab(n){cur=n;cards.forEach((c,i)=>c.classList.toggle('hide',i!=n));tabs.forEach((c,i)=>c.classList.toggle('on',i==n));if(n==0)cget('/chess');if(n==1)get('/ttt').then(showT);if(n==4)fget('');if(n==5)dget('');if(n!=3)live(false)}
// focus timer and dance
let fo=0,da=0,tick=0;const again=(n,f)=>{clearTimeout(tick);tick=setTimeout(()=>{if(cur==n)f('')},1000)};
function fget(q){get('/focus'+q).then(j=>{fo=j.phase;const m=fo?j.left:$('fm').value*60;$('fl').textContent=(m/60|0)+':'+String(m%60).padStart(2,'0');$('ft').textContent=j.error||(fo==1?'Studying, round '+j.round+' of '+j.rounds:fo?'Break time!':'Study with MOCHI');$('fs').classList.toggle('hide',fo>0);$('fg').textContent=fo?'Stop':'Start studying';if(!j.error)again(4,fget)}).catch(()=>{$('ft').textContent='Lost MOCHI. Trying again…';again(4,fget)})}
function fgo(){fget(fo?'?do=stop':'?do=start&m='+$('fm').value+'&b='+$('fb').value+'&r='+$('fr').value)}
function dget(q){get('/dance'+q).then(j=>{da=j.on;$('dt').textContent=!da?'MOCHI is resting':j.bpm?'Dancing!':'Listening for music…';$('db').textContent=da&&j.bpm?j.bpm+' bpm':'♪';$('dg').textContent=da?'Stop dancing':'Start dancing';again(5,dget)}).catch(()=>{$('dt').textContent='Lost MOCHI. Trying again…';again(5,dget)})}
function dgo(){dget(da?'?do=stop':'?do=start')}
// chess
const G=' ♟♞♝♜♛♚',L=' pnbrqk';let C=null,sel=-1,poll=0;
const sq=i=>'abcdefgh'[i&7]+(8-(i>>3));
function cget(u){return get(u).then(j=>{C=j;sel=-1;draw();clearTimeout(poll);if(j.thinking&&cur==0)poll=setTimeout(()=>cget('/chess'),500)}).catch(()=>{$('ct').textContent='Lost MOCHI. Trying again…';clearTimeout(poll);poll=setTimeout(()=>{if(cur==0)cget('/chess')},2000)})}
function cnew(s){cget('/chess/new?side='+s+'&level='+$('lv').value)}
function draw(){const f=C.you=='b',g=$('cb');g.innerHTML='';$('ct').textContent=C.text;
const tos=sel<0?[]:C.legal.filter(m=>m.slice(0,2)==sq(sel)).map(m=>m.slice(2,4));
for(let n=0;n<64;n++){const i=f?63-n:n,c=C.board[i],e=document.createElement('button'),s=sq(i);let k=(((i>>3)+i)&1)?'d':'';
if(c!='.'){const w=c<'a';k+=w?' w':' k';e.textContent=G[L.indexOf(c.toLowerCase())]+'\uFE0E'}
if(C.last&&(C.last.slice(0,2)==s||C.last.slice(2,4)==s))k+=' last';if(i==sel)k+=' sel';if(tos.includes(s))k+=' to'+(c!='.'?' x':'');
e.className=k;e.setAttribute('aria-label',s+(c=='.'?'':' '+(c<'a'?'white ':'black ')+{p:'pawn',n:'knight',b:'bishop',r:'rook',q:'queen',k:'king'}[c.toLowerCase()]));e.onclick=()=>pick(i);g.appendChild(e)}}
function pick(i){if(!C||C.thinking||C.over)return;const m=sel<0?0:C.legal.find(m=>m.slice(0,4)==sq(sel)+sq(i));
if(m){C.board=[...C.board].map((c,n)=>n==i?C.board[sel]:n==sel?'.':c).join('');C.last=m;C.legal=[];sel=-1;C.text='MOCHI is thinking…';C.thinking=1;draw();cget('/chess/move?m='+m);return}
sel=i!=sel&&C.legal.some(m=>m.slice(0,2)==sq(i))?i:-1;draw()}
// rock paper scissors, tic-tac-toe
function showR(j){$('rs').textContent='You '+j.you+' : '+j.me+' MOCHI · first to 3';$('rr').textContent=j.text||'Pick one!'}
function rps(p){if(busy)return;busy=1;get('/rps?p='+p).then(j=>{showR(j);$('rr').textContent=E[p]+' vs '+E[j.mochi]+'  '+j.text}).finally(()=>busy=0)}
function showT(j){$('b').innerHTML='';[...j.board].forEach((c,i)=>{let x=document.createElement('button');x.textContent=c==' '?'':c;x.setAttribute('aria-label','cell '+(i+1)+' '+c);if(c=='O')x.className='o';x.onclick=()=>move(i);$('b').appendChild(x)});$('tr').textContent=j.text}
function move(i){if(busy)return;busy=1;get('/ttt/move?c='+i).then(showT).finally(()=>busy=0)}
function tnew(f){get('/ttt/new?first='+f).then(showT)}
// camera: one picture after another, straight from the robot
let on=false,off=0;const im=$('live');
function live(v){if(v==on)return;on=v;$('lb').textContent=v?'Stop':'Start live view';$('lt').textContent=v?'Connecting…':'Camera is off';if(v){off=Date.now()+3e5;shot()}else im.removeAttribute('src')}
function shot(){if(!on)return;if(Date.now()>off||document.hidden)return live(false);im.src='http://'+location.hostname+':81/live.jpg?t='+Date.now()}
im.onload=()=>{if(on){$('lt').textContent='Live';setTimeout(shot,30)}};
im.onerror=()=>{if(on)get('/status').then(j=>{$('lt').textContent=!j.camera?'The camera is not connected to MOCHI':j.busy?'Paused while MOCHI is talking':'Trying again…'}).catch(()=>{$('lt').textContent='Lost MOCHI. Trying again…'}).finally(()=>setTimeout(shot,1000))};
tab(0);
</script></body></html>)HTML";
