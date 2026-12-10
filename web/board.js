'use strict';
/* Board menu page: everything the SSH login menu does, plus a real terminal (the same login the SSH
   menu opens). The terminal is a small VT100/xterm subset: colours (16, 256 and true colour), cursor
   moves, erase, scrolling and scrollback; enough for the ORPHAN/L3+ menu, the shell, logs and tail -f. */

const VT_BASE=['#1b2532','#f09191','#78e9be','#efbc70','#7aa2f7','#c792ea','#7fdbca','#d0d8e2','#5c6b7c','#ff9e9e','#9ff5d0','#ffd08a','#9ab8ff','#ddb0ff','#a3f0e0','#ffffff'];
function vtColor(n){if(n<16)return VT_BASE[n];if(n<232){n-=16;const v=[0,95,135,175,215,255];return`rgb(${v[Math.floor(n/36)]},${v[Math.floor(n/6)%6]},${v[n%6]})`}const g=8+(n-232)*10;return`rgb(${g},${g},${g})`}

class VT{
 constructor(el,rows,cols){this.el=el;this.scroll=[];this.resize(rows,cols);this.reset();this.pending=false}
 reset(){this.x=0;this.y=0;this.st={};this.saved={x:0,y:0};this.top=0;this.bot=this.rows-1;this.wrapNext=false;this.esc='';this.mode=0;this.cursorOn=true;this.grid=this.blank(this.rows)}
 blank(n){const g=[];for(let i=0;i<n;i++)g.push(this.line());return g}
 line(){const l=[];for(let i=0;i<this.cols;i++)l.push({c:' ',s:this.st&&this.st.bg!==undefined?{bg:this.st.bg}:null});return l}
 resize(rows,cols){const old=this.grid;this.rows=rows;this.cols=cols;this.grid=this.blank(rows);if(old){const off=Math.max(0,old.length-rows);for(let y=0;y<rows&&y+off<old.length;y++)for(let x=0;x<cols&&x<old[y+off].length;x++)this.grid[y][x]=old[y+off][x]}this.top=0;this.bot=rows-1;this.x=Math.min(this.x||0,cols-1);this.y=Math.min(this.y||0,rows-1)}
 scrollUp(){const l=this.grid.splice(this.top,1)[0];if(this.top===0){this.scroll.push(l);if(this.scroll.length>2000)this.scroll.shift()}this.grid.splice(this.bot,0,this.line())}
 scrollDown(){this.grid.splice(this.bot,1);this.grid.splice(this.top,0,this.line())}
 nl(){if(this.y===this.bot)this.scrollUp();else if(this.y<this.rows-1)this.y++}
 put(ch){if(this.wrapNext){this.x=0;this.nl();this.wrapNext=false}this.grid[this.y][this.x]={c:ch,s:Object.keys(this.st).length?{...this.st}:null};if(this.x===this.cols-1)this.wrapNext=true;else this.x++}
 clamp(){this.x=Math.max(0,Math.min(this.cols-1,this.x));this.y=Math.max(0,Math.min(this.rows-1,this.y));this.wrapNext=false}
 eraseLine(y,a,b){for(let x=a;x<b;x++)this.grid[y][x]={c:' ',s:this.st.bg!==undefined?{bg:this.st.bg}:null}}
 sgr(p){if(!p.length)p=[0];for(let i=0;i<p.length;i++){const n=p[i]||0;
  if(n===0)this.st={};else if(n===1)this.st.b=1;else if(n===2)this.st.dim=1;else if(n===22){delete this.st.b;delete this.st.dim}else if(n===4)this.st.u=1;else if(n===24)delete this.st.u;else if(n===7)this.st.inv=1;else if(n===27)delete this.st.inv;
  else if(n>=30&&n<=37)this.st.fg=vtColor(n-30);else if(n>=90&&n<=97)this.st.fg=vtColor(n-82);else if(n===39)delete this.st.fg;
  else if(n>=40&&n<=47)this.st.bg=vtColor(n-40);else if(n>=100&&n<=107)this.st.bg=vtColor(n-92);else if(n===49)delete this.st.bg;
  else if(n===38||n===48){const k=n===38?'fg':'bg';if(p[i+1]===5){this.st[k]=vtColor(p[i+2]||0);i+=2}else if(p[i+1]===2){this.st[k]=`rgb(${p[i+2]||0},${p[i+3]||0},${p[i+4]||0})`;i+=4}}}}
 csi(seq){const fin=seq[seq.length-1],priv=seq[0]==='?',p=seq.slice(priv?1:0,-1).split(';').map(v=>v===''?undefined:Number(v)),a=p[0]??1;
  switch(fin){
  case'm':this.sgr(p.map(v=>v??0));break;
  case'H':case'f':this.y=(p[0]??1)-1;this.x=(p[1]??1)-1;this.clamp();break;
  case'A':this.y-=a;this.clamp();break;case'B':case'e':this.y+=a;this.clamp();break;case'C':case'a':this.x+=a;this.clamp();break;case'D':this.x-=a;this.clamp();break;
  case'E':this.y+=a;this.x=0;this.clamp();break;case'F':this.y-=a;this.x=0;this.clamp();break;
  case'G':case'`':this.x=a-1;this.clamp();break;case'd':this.y=a-1;this.clamp();break;
  case'J':{const m=p[0]??0;if(m===0){this.eraseLine(this.y,this.x,this.cols);for(let y=this.y+1;y<this.rows;y++)this.eraseLine(y,0,this.cols)}else if(m===1){this.eraseLine(this.y,0,this.x+1);for(let y=0;y<this.y;y++)this.eraseLine(y,0,this.cols)}else{for(let y=0;y<this.rows;y++)this.eraseLine(y,0,this.cols)}break}
  case'K':{const m=p[0]??0;if(m===0)this.eraseLine(this.y,this.x,this.cols);else if(m===1)this.eraseLine(this.y,0,this.x+1);else this.eraseLine(this.y,0,this.cols);break}
  case'P':{const r=this.grid[this.y];r.splice(this.x,Math.min(a,this.cols-this.x));while(r.length<this.cols)r.push({c:' ',s:null});break}
  case'@':{const r=this.grid[this.y];for(let i=0;i<a;i++)r.splice(this.x,0,{c:' ',s:null});r.length=this.cols;break}
  case'X':this.eraseLine(this.y,this.x,Math.min(this.cols,this.x+a));break;
  case'L':for(let i=0;i<a;i++){this.grid.splice(this.bot,1);this.grid.splice(this.y,0,this.line())}break;
  case'M':for(let i=0;i<a;i++){this.grid.splice(this.y,1);this.grid.splice(this.bot,0,this.line())}break;
  case'S':for(let i=0;i<a;i++)this.scrollUp();break;case'T':for(let i=0;i<a;i++)this.scrollDown();break;
  case'r':this.top=(p[0]??1)-1;this.bot=(p[1]??this.rows)-1;if(this.top<0||this.bot>=this.rows||this.top>=this.bot){this.top=0;this.bot=this.rows-1}this.x=0;this.y=0;break;
  case's':this.saved={x:this.x,y:this.y};break;case'u':this.x=this.saved.x;this.y=this.saved.y;this.clamp();break;
  case'h':case'l':if(priv&&p.includes(25))this.cursorOn=fin==='h';if(priv&&(p.includes(1049)||p.includes(47))){this.grid=this.blank(this.rows);this.x=this.y=0}break;
  }}
 write(s){for(const ch of s){
  if(this.mode===1){if(ch==='['){this.mode=2;this.esc=''}else if(ch===']'){this.mode=3}else if(ch==='('||ch===')'){this.mode=4}else{if(ch==='7')this.saved={x:this.x,y:this.y};else if(ch==='8'){this.x=this.saved.x;this.y=this.saved.y}else if(ch==='c')this.reset();else if(ch==='M'){if(this.y===this.top)this.scrollDown();else this.y--}else if(ch==='D')this.nl();else if(ch==='E'){this.x=0;this.nl()}this.mode=0}continue}
  if(this.mode===2){this.esc+=ch;if(ch>='@'&&ch<='~'){this.csi(this.esc);this.mode=0}else if(this.esc.length>40)this.mode=0;continue}
  if(this.mode===3){if(ch==='\x07'||ch==='\x1b'||ch==='\\'){this.mode=0}continue}
  if(this.mode===4){this.mode=0;continue}
  const c=ch.charCodeAt(0);
  if(ch==='\x1b'){this.mode=1;continue}
  if(ch==='\r'){this.x=0;this.wrapNext=false}else if(ch==='\n'||ch==='\v'||ch==='\f'){this.nl();this.wrapNext=false}else if(ch==='\b'){if(this.x>0)this.x--;this.wrapNext=false}else if(ch==='\t'){this.x=Math.min(this.cols-1,(Math.floor(this.x/8)+1)*8)}else if(c<32||c===127){}else this.put(ch)}
  this.schedule()}
 schedule(){if(this.pending)return;this.pending=true;requestAnimationFrame(()=>{this.pending=false;this.render()})}
 rowNode(l,cy){const div=document.createElement('div');let run='',key=null,sty=null;
  const flush=()=>{if(!run)return;const sp=document.createElement('span');sp.textContent=run;if(sty){let fg=sty.fg,bg=sty.bg;if(sty.inv){[fg,bg]=[bg||'var(--term-bg)',fg||'var(--term-fg)']}if(fg)sp.style.color=fg;if(bg)sp.style.background=bg;if(sty.b)sp.style.fontWeight='700';if(sty.dim)sp.style.opacity='.65';if(sty.u)sp.style.textDecoration='underline';if(sty.cur)sp.className='vt-cursor'}div.append(sp);run=''};
  for(let x=0;x<l.length;x++){let s=l[x].s;if(x===cy){s={...(s||{}),cur:1}}const k=s?JSON.stringify(s):'';if(k!==key){flush();key=k;sty=s}run+=l[x].c}flush();return div}
 render(){const atBottom=this.el.scrollTop+this.el.clientHeight>=this.el.scrollHeight-4;const f=document.createDocumentFragment();for(const l of this.scroll.slice(-500))f.append(this.rowNode(l,-1));this.grid.forEach((l,y)=>f.append(this.rowNode(l,this.cursorOn&&y===this.y?this.x:-1)));this.el.replaceChildren(f);if(atBottom)this.el.scrollTop=this.el.scrollHeight}
}

/* ---------- terminal session ---------- */
const term={vt:null,off:0,open:false,loop:false,out:'',timer:null,busy:false};
function termSize(){const el=$('vt'),probe=node('span','MMMMMMMMMM');probe.style.visibility='hidden';probe.style.position='absolute';el.append(probe);const w=probe.getBoundingClientRect().width/10||7.2;probe.remove();const cols=Math.max(40,Math.min(160,Math.floor((el.clientWidth-24)/w)));return{rows:32,cols}}
async function termCall(op,data={}){const r=await api('term-'+op,data);const j=await r.json().catch(()=>({}));if(!r.ok)throw Object.assign(new Error(j.error||('HTTP '+r.status)),{status:r.status});return j}
function termState(t){$('term-state').textContent=t;$('term-open').textContent=term.open?'Reconnect':'Open terminal'}
async function termOpen(){if(!settings)return;const sz=termSize();if(!term.vt)term.vt=new VT($('vt'),sz.rows,sz.cols);else term.vt.resize(sz.rows,sz.cols);
 termState('Connecting…');await termCall('open',{});await termCall('resize',sz).catch(()=>{});term.open=true;term.off=0;term.vt.reset();term.vt.scroll=[];termState('● Connected: root shell on the board');$('vt').focus();if(!term.loop)termLoop()}
async function termLoop(){term.loop=true;try{while(term.open){let r;try{r=await termCall('read',{off:term.off})}catch(e){if(e.status===410){term.open=false;termState('Session closed. Open a new terminal to start again.');break}await new Promise(z=>setTimeout(z,1500));continue}
  if(r.data)term.vt.write(r.data);term.off=r.off;if(r.exited&&!r.data){term.open=false;term.vt.write('\r\n\x1b[38;5;244m[session ended]\x1b[0m\r\n');termState('Session ended (you logged out). Open a new terminal to start again.');break}}}finally{term.loop=false}}
// keys go out strictly one request at a time, in order; whatever is typed meanwhile rides with the next one
function termSend(s){if(!term.open)return;term.out+=s;if(!term.timer&&!term.busy)term.timer=setTimeout(termFlush,25)}
async function termFlush(){term.timer=null;if(term.busy||!term.out)return;const d=term.out;term.out='';term.busy=true;try{await termCall('write',{data:d})}catch(e){notify(e.message,true)}finally{term.busy=false;if(term.out)termFlush()}}
const KEYS={Enter:'\r',Backspace:'\x7f',Tab:'\t',Escape:'\x1b',ArrowUp:'\x1b[A',ArrowDown:'\x1b[B',ArrowRight:'\x1b[C',ArrowLeft:'\x1b[D',Home:'\x1b[H',End:'\x1b[F',Delete:'\x1b[3~',PageUp:'\x1b[5~',PageDown:'\x1b[6~',Insert:'\x1b[2~'};
$('vt').addEventListener('keydown',e=>{if(!term.open)return;if((e.ctrlKey||e.metaKey)&&e.key==='v')return;if(e.ctrlKey&&e.shiftKey&&e.key==='C')return;let s=null;
 if(e.ctrlKey&&!e.altKey&&e.key.length===1){const k=e.key.toUpperCase().charCodeAt(0);if(k>=64&&k<=95)s=String.fromCharCode(k-64);else if(e.key===' ')s='\x00'}else if(KEYS[e.key])s=KEYS[e.key];else if(e.key.length===1&&!e.metaKey)s=(e.altKey?'\x1b':'')+e.key;
 if(s!==null){e.preventDefault();termSend(s)}});
$('vt').addEventListener('paste',e=>{if(!term.open)return;e.preventDefault();termSend((e.clipboardData.getData('text')||'').replace(/\r?\n/g,'\r'))});
$('term-open').onclick=()=>action(termOpen);
$('term-close').onclick=()=>action(async()=>{await termCall('close',{}).catch(()=>{});term.open=false;termState('Closed.')});
$('term-ctrlc').onclick=()=>{termSend('\x03');$('vt').focus()};
$('term-menu').onclick=()=>{termSend('\x03');setTimeout(()=>termSend('menu\r'),150);$('vt').focus()};
window.addEventListener('resize',()=>{if(term.open&&term.vt){const sz=termSize();if(sz.cols!==term.vt.cols){term.vt.resize(sz.rows,sz.cols);term.vt.render();termCall('resize',sz).catch(()=>{})}}});

/* ---------- menu actions ---------- */
let board=null,jobTimer=null;
const ansiStrip=s=>String(s||'').replace(/\x1b\[[0-9;?]*[ -\/]*[@-~]/g,'').replace(/\x1b[()][0-9A-Za-z]/g,'');
function fmtUp(s){s=Math.floor(s||0);const d=Math.floor(s/86400),h=Math.floor(s%86400/3600),m=Math.floor(s%3600/60);return(d?d+'d ':'')+h+'h '+m+'m'}
async function loadBoard(){board=await request('board');const b=board,hb=b.mode==='hashboards';
 $('bm-mode').textContent=hb?'Hashboard mining (stock cgminer)':'CPU mining (l3cpu on the control board)';
 $('bm-state').textContent=b.paused?'Paused':'Mining';$('bm-state').className='pill '+(b.paused?'warn':'ok');
 $('bm-mine').textContent=b.paused?'▶ Resume mining':'⏸ Pause mining';
 $('bm-target').textContent=hb?'CPU mining':'hashboard mining';$('bm-switch').textContent='Switch to '+(hb?'CPU mining':'hashboard mining');
 $('bm-hb-warn').hidden=hb;$('bm-board').textContent=`${b.mhz} MHz · load ${b.load||'—'} · fan ${b.fan_pct||'100'}% · up ${fmtUp(b.uptime)}`;
 const t=b.tools||{},missing=Object.keys(t).filter(k=>!t[k]&&k!=='lofi'&&k!=='mpuclk');$('bm-tools').hidden=!missing.length;$('bm-tools').textContent='Board tools missing on this board: '+missing.join(', ')+'. Those buttons stay off. Install the ORPHAN/L3+ board tools (board-tools/ in the repository) to use them.';
 // demo
 const sel=$('bm-effect');if(sel.options.length!==(b.effects||[]).length){sel.replaceChildren();(b.effects||[]).forEach((n,i)=>{const o=node('option',(i+1)+'. '+n);o.value=n;sel.append(o)})}
 $('bm-demo-state').textContent=hb?'Off in hashboard mode: the hashboards need the I2C bus. Switch to CPU mining for the show.':b.demo_running?(b.demo_effect?'Looping '+b.demo_effect+' on the OLED':'The full show is playing on the OLED'):b.paused?'Mining is paused, so the show plays by itself':'Status screen';
 for(const id of['bm-demo-all','bm-demo-one','bm-effect','bm-demo-pause'])$(id).disabled=hb||!t.oled||!!b.preview;$('bm-demo-stop').disabled=!!b.preview;
 // hashboards
 const list=$('bm-conn');list.replaceChildren();for(const c of b.connectors){const li=node('span',`J${c.j} · ${c.known?(c.present?'hashboard detected':'empty'):'unknown'}`,'pill '+(c.present?'ok':'off'));list.append(li)}
 $('bm-hb-run').disabled=!t.hbcheck||b.cgminer_running||!!b.preview;$('bm-hb-note').textContent=b.cgminer_running?'cgminer is running the hashboards. Pause mining first, then run the check.':'';
 $('bm-mine').disabled=!t.mine||!!b.preview;$('bm-switch').disabled=!t['boot.sh']||!!b.preview;$('bm-beep').disabled=!t.beep||!!b.preview;$('bm-selftest').disabled=!t.l3cpu||!!b.preview;
 $('bm-fan').disabled=hb||!!b.preview;$('bm-fan-save').disabled=hb||!!b.preview;if(b.fan_pct&&document.activeElement!==$('bm-fan')){$('bm-fan').value=b.fan_pct;$('bm-fan-out').textContent=b.fan_pct+'%'}
 $('bm-fan-note').textContent=hb?'Hashboard mode: cgminer sets the fans from the board temperatures.':'Saved and applied at every boot.';
 for(const id of['term-open','term-close','term-ctrlc','term-menu'])$(id).disabled=!!b.preview;if(b.preview)termState('The terminal works on the board, not in this preview.');
 if(b.job?.running&&!jobTimer)watchJob()}
async function watchJob(){clearInterval(jobTimer);const tick=async()=>{try{const j=await request('board-job-log');$('bm-job-name').textContent=j.name||'Board job';$('bm-job-log').textContent=ansiStrip(j.text)||'Starting…';$('bm-job-log').scrollTop=1e9;$('bm-job').hidden=false;if(!j.running){clearInterval(jobTimer);jobTimer=null;$('bm-job-name').textContent=(j.name||'Board job')+' · finished'}}catch(e){clearInterval(jobTimer);jobTimer=null}};jobTimer=setInterval(tick,1500);tick()}
async function boardPost(act,data,msg){const r=await request(act,data);if(r.error)throw new Error(r.error);notify(r.message||msg||'Done');await loadBoard();return r}
$('bm-mine').onclick=()=>action(()=>boardPost('board-mine',{on:!!board?.paused}));
$('bm-switch').onclick=()=>action(async()=>{const to=board.mode==='hashboards'?'cpu':'hashboards';const typed=$('bm-yes').value.trim();if(typed!=='YES')throw new Error('Type YES in the box to switch modes. The board reboots.');await boardPost('board-mode',{mode:to,confirm:typed});$('bm-yes').value=''});
$('bm-demo-all').onclick=()=>action(()=>boardPost('board-demo',{op:'all',pause:$('bm-demo-pause').checked}));
$('bm-demo-one').onclick=()=>action(()=>boardPost('board-demo',{op:'effect',effect:$('bm-effect').value,pause:$('bm-demo-pause').checked}));
$('bm-demo-stop').onclick=()=>action(()=>boardPost('board-demo',{op:'stop'}));
$('bm-beep').onclick=()=>action(()=>boardPost('board-beep',{},'Played the share sound'));
$('bm-fan').oninput=()=>$('bm-fan-out').textContent=$('bm-fan').value+'%';
$('bm-fan-save').onclick=()=>action(()=>boardPost('fan-save',{percent:Number($('bm-fan').value)},'Fan speed saved'));
$('bm-selftest').onclick=()=>action(async()=>{await boardPost('board-job',{job:'selftest'},'Speed test started');watchJob()});
$('bm-hb-run').onclick=()=>action(async()=>{const go=$('bm-go').value.trim();if(go.toUpperCase()!=='GO')throw new Error('Type GO in the box to power the hashboard for the test.');await boardPost('board-job',{job:'hbcheck',connector:Number($('bm-hb-j').value),confirm:go},'Health check started');$('bm-go').value='';watchJob()});
$('bm-reboot').onclick=()=>action(async()=>{if($('bm-reboot-yes').value.trim()!=='YES')throw new Error('Type YES in the box to reboot the board.');const r=await request('reboot',{confirm:true});if(r.error)throw new Error(r.error);notify('Rebooting. Back in about a minute.')});
document.querySelectorAll('[data-goto]').forEach(b=>b.onclick=()=>document.querySelector(`nav button[data-page="${b.dataset.goto}"]`)?.click());
document.querySelector('nav button[data-page="board"]')?.addEventListener('click',()=>action(loadBoard));
setInterval(()=>{if(!document.hidden&&!$('board').hidden)loadBoard().catch(()=>{})},5000);

/* ---------- CPU miner pool card (Pools page) ---------- */
async function loadCPUPool(){const p=await request('cpu-pool');$('cp-pool').value=p.pool||'';$('cp-worker').value=p.worker||'';$('cp-pass').value=p.pass||'x';$('cp-algo').value=p.algo||'yespowerr16';
 $('cp-pool').placeholder=(p.default_pool||{})[$('cp-algo').value]||'';const d=p.dev_support||{};
 $('cp-dev').textContent=d.enabled&&d.percent>0?`Dev support: ${d.percent}% of each hour mines for the developer (Rev. J. Money), the same setting as the hashboards. Change it or turn it off on the Dev support page.`:'Dev support is off (Dev support page).';
 const m=last?.board_mode||'hashboards';$('cp-mode').textContent=m==='cpu'?'IN USE':'IDLE (hashboard mode)';$('cp-mode').className='pill '+(m==='cpu'?'ok':'warn');$('cp-save').disabled=!!last?.preview}
$('cp-algo').onchange=()=>action(async()=>{const p=await request('cpu-pool');$('cp-pool').placeholder=(p.default_pool||{})[$('cp-algo').value]||''});
$('cp-save').onclick=()=>action(async()=>{const r=await request('cpu-pool-save',{pool:$('cp-pool').value,worker:$('cp-worker').value,pass:$('cp-pass').value,algo:$('cp-algo').value});if(r.error)throw new Error(r.error);notify(r.message||'Saved');await loadCPUPool()});
document.querySelector('nav button[data-page="pools"]')?.addEventListener('click',()=>action(loadCPUPool));

/* ---------- deep links: /#/board, /#/pools ... open that page; the address follows the page ---------- */
document.querySelectorAll('nav button[data-page]').forEach(b=>b.addEventListener('click',()=>{if(location.hash!=='#/'+b.dataset.page)history.replaceState(null,'','#/'+b.dataset.page)}));
function openHashPage(){const id=location.hash.replace(/^#\/?/,'');const b=id&&document.querySelector(`nav button[data-page="${CSS.escape(id)}"]`);if(b&&!b.classList.contains('active'))b.click()}
window.addEventListener('hashchange',openHashPage);openHashPage();
