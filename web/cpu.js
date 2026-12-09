'use strict';
// CPU-miner mode for the L3+ control board: live core animation, charts, stats and earnings estimate.
// Uses $, fmt, node and chart from app.js. History stays in this browser, like the ASIC charts.
const cpuKey='l3lab-cpu-history-v1:'+location.host;
let cpuHist=[];try{cpuHist=JSON.parse(localStorage.getItem(cpuKey)||'[]');if(!Array.isArray(cpuHist))cpuHist=[]}catch{}
let cpuLast=null,cpuHashBase=null,cpuTicker=null;
const reduceMotion=matchMedia('(prefers-reduced-motion: reduce)').matches;
function dur(sec){sec=Math.max(0,Math.floor(sec||0));const d=Math.floor(sec/86400),h=Math.floor(sec%86400/3600),m=Math.floor(sec%3600/60);return d?`${d}d ${h}h`:h?`${h}h ${m}m`:m?`${m}m ${sec%60}s`:`${sec}s`}
function doge(v){if(!Number.isFinite(v))return '—';return v>=1?fmt(v,2):v>=0.01?fmt(v,4):v.toPrecision(2)}
function usd(v){if(!Number.isFinite(v))return '—';return v>=0.01?'$'+fmt(v,2):'$'+v.toPrecision(2)}
// Smoothly count a number up or down to its new value.
function tween(el,to,digits,suffix=''){const from=Number(el.dataset.v||to);el.dataset.v=to;if(reduceMotion||!Number.isFinite(from)){el.textContent=fmt(to,digits)+suffix;return}const t0=performance.now();const step=t=>{const k=Math.min(1,(t-t0)/700),e=1-Math.pow(1-k,3);el.textContent=fmt(from+(to-from)*e,digits)+suffix;if(k<1)requestAnimationFrame(step)};requestAnimationFrame(step)}
function burst(text){const core=$('cpu-core');core.classList.remove('hit');void core.offsetWidth;core.classList.add('hit');const toast=node('div',text,'share-toast');$('cpu-hero').append(toast);setTimeout(()=>toast.remove(),2600)}
function cpuCharts(){if(!$('cpu-hash-chart'))return;const minutes=Number($('cpu-range').value||60),now=Date.now()/1000,rows=cpuHist.filter(p=>p.time>=now-minutes*60);
  chart('cpu-hash-chart',rows.map(p=>({time:p.time,value:p.hashrate})),'var(--accent)','Hashrate in H/s');
  chart('cpu-share-chart',rows.map(p=>({time:p.time,value:p.accepted})),'var(--amber)','Accepted shares since the miner started')}
function renderCPU(s){
  document.body.classList.add('cpu-mode');
  const c=s.cpu||{},e=c.earnings||{},sys=c.system||{},prev=cpuLast;cpuLast=s;
  $('connection').textContent=c.connected?'● MINING':'● RECONNECTING';
  $('mode-label').textContent='ANTMINER L3+ / CPU MINER · '+String(s.algo||'').toUpperCase();
  $('preview-banner').hidden=!s.preview;
  // hero: live rate, core speed follows the hashrate (a full turn per hash, capped)
  tween($('cpu-rate'),s.hashrate,2,' H/s');
  $('cpu-avg').textContent='Average '+fmt(s.average_hashrate,2)+' H/s since the miner started';
  const spin=s.hashrate>0?Math.min(20,Math.max(1.2,6/s.hashrate)):0;
  $('cpu-core').style.setProperty('--spin',spin?spin+'s':'0s');$('cpu-core').classList.toggle('idle',!c.connected||!spin);
  const pool=(s.pools||[])[0]||{};
  $('cpu-pool').textContent=pool.url?pool.url.replace('stratum+tcp://',''):'—';
  $('cpu-pool-state').textContent=c.connected?'CONNECTED':'RECONNECTING';$('cpu-pool-state').className='pill '+(c.connected?'ok':'warn');
  const perShare=c.difficulty*65536,secs=s.average_hashrate>0?perShare/s.average_hashrate:null;
  $('cpu-share-every').textContent=secs?'one share about every '+dur(secs):'—';
  // metrics
  tween($('cpu-accepted'),s.accepted,0);
  const total=s.accepted+s.rejected;$('cpu-rejected').textContent=fmt(s.rejected)+' rejected · '+(total?fmt(100*s.accepted/total,1):'—')+'% accepted';
  $('cpu-diff').textContent=fmt(c.difficulty,4);$('cpu-per-share').textContent='≈ '+fmt(perShare)+' hashes per share';
  $('cpu-uptime').textContent=dur(s.elapsed);$('cpu-board-up').textContent='Board up '+dur(sys.uptime);
  // ticking hash counter between polls
  cpuHashBase={hashes:c.hashes,at:performance.now(),rate:s.hashrate};
  if(!cpuTicker){const tick=()=>{if(cpuHashBase){const v=cpuHashBase.hashes+cpuHashBase.rate*(performance.now()-cpuHashBase.at)/1000;$('cpu-hashes').textContent=fmt(Math.floor(v))}cpuTicker=requestAnimationFrame(tick)};cpuTicker=requestAnimationFrame(tick)}
  // earnings
  const day=e.doge_per_day,ud=e.usd_per_day;
  for(const[id,mul]of[['day',1],['week',7],['month',30.44],['year',365.25]]){$('earn-'+id).textContent=doge(day*mul)+' DOGE';$('earn-'+id+'-usd').textContent=usd(ud*mul)}
  $('earn-sofar').textContent=doge(e.doge_earned)+' DOGE';
  $('earn-note').textContent=`Estimate. Rates from ${e.rates_date||'?'}: pool pays about ${usd((e.usd_per_hs_day||0))} per H/s per day, DOGE at $${fmt(e.doge_usd,4)}. Mining-Dutch converts Yenten to DOGE; your account page shows the real balance.`;
  const pct=Math.min(100,(e.doge_earned||0)*100);$('earn-bar').style.width=Math.max(pct,0.6)+'%';
  $('earn-bar-label').textContent=(day>0?pct.toPrecision(2)+'% of the way to 1 DOGE · about '+dur(86400/day)+' per DOGE at this rate':'—');
  // stats
  const rows=[['Algorithm',String(s.algo||'').toUpperCase()],['Worker',pool.worker||'—'],['Shares sent',fmt(c.submitted)],['Pool difficulty',fmt(c.difficulty,4)],['Board load',(sys.load||[]).map(v=>fmt(v,2)).join(' · ')||'—'],['Board memory',sys.mem_total_mb?fmt(sys.mem_used_mb)+' / '+fmt(sys.mem_total_mb)+' MB':'—'],['Miner up',dur(s.elapsed)]];
  const tb=$('cpu-stats');tb.replaceChildren();for(const[k,v]of rows){const tr=node('tr');tr.append(node('th',k),node('td',v));tb.append(tr)}
  // share burst when the pool accepts a new share
  if(prev&&s.accepted>prev.accepted&&s.elapsed>=prev.elapsed)burst(s.accepted-prev.accepted>1?`+${s.accepted-prev.accepted} shares accepted`:'Share accepted!');
  if(prev&&s.rejected>prev.rejected&&s.elapsed>=prev.elapsed)notify('The pool rejected a share',true);
  // history (a miner restart resets its counters: keep the chart honest by starting fresh)
  if(cpuHist.length&&s.accepted<cpuHist[cpuHist.length-1].accepted)cpuHist=[];
  if(!cpuHist.length||s.time-cpuHist[cpuHist.length-1].time>=8){cpuHist.push({time:s.time,hashrate:s.hashrate,accepted:s.accepted});cpuHist=cpuHist.filter(p=>p.time>Date.now()/1000-24*3600).slice(-8640);try{localStorage.setItem(cpuKey,JSON.stringify(cpuHist))}catch{}}
  cpuCharts();
  $('updated').textContent='Updated '+new Date(s.time*1000).toLocaleTimeString();
  if(s.warnings&&s.warnings.length&&$('error').hidden)notify(s.warnings.join(' · '),true);
}
document.addEventListener('DOMContentLoaded',()=>{if($('cpu-range'))$('cpu-range').onchange=cpuCharts});
