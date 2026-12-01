#pragma once
// Browser-side Connection History viewer. Stored in firmware flash.
// No CDN or external scripts: works on the Cardputer hotspot without internet.
static const char CONNECTION_HISTORY_HTML[] PROGMEM = R"M5HIST(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>M5Knife — Connection History</title>
<style>
:root{color-scheme:dark;--bg:#0a1118;--panel:#111e27;--edge:#293c48;--text:#e3ebed;--muted:#a2b3bd;--up:#26a366;--down:#df4850;--unknown:#596873}
*{box-sizing:border-box}body{font:14px system-ui,Arial,sans-serif;margin:0;background:var(--bg);color:var(--text)}
header{display:flex;align-items:center;gap:18px;flex-wrap:wrap;padding:15px 22px;border-bottom:1px solid var(--edge);background:#101d25}
header strong{font-size:23px;color:#63e6a0}header span{font-size:17px;color:var(--muted)}a{color:#65e8aa}
main{max-width:1320px;margin:auto;padding:18px}.muted{color:var(--muted)}.tiny{font-size:12px}
.card{border:1px solid var(--edge);border-radius:9px;background:var(--panel);padding:16px;margin-bottom:15px}
.controls{display:flex;flex-wrap:wrap;gap:12px;align-items:center}.controls label{display:flex;gap:6px;align-items:center}
button,select,input[type=date],.btn{background:#1a2933;color:var(--text);border:1px solid #415765;border-radius:5px;padding:8px 11px;font:inherit;cursor:pointer}
button.primary{background:#16864f;border-color:#29b977;color:white}button:disabled{opacity:.5;cursor:default}
.grid{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:10px}.metric{background:#192b35;border-radius:7px;padding:12px}
.metric b{display:block;font-size:21px;margin-top:5px;font-variant-numeric:tabular-nums}
.legend{display:flex;gap:17px;flex-wrap:wrap;margin:12px 0;color:var(--muted)}.swatch{display:inline-block;width:13px;height:13px;border-radius:3px;vertical-align:middle;margin-right:4px}
.up{background:var(--up)}.down{background:var(--down)}.unknown{background:var(--unknown)}
.scroll{overflow-x:auto}.plot{min-width:640px}.axis,.lane{display:grid;grid-template-columns:85px minmax(0,1fr);gap:8px;align-items:center}
.axis{margin-bottom:4px}.ticks{position:relative;height:16px;font-size:11px;color:var(--muted);font-variant-numeric:tabular-nums}.ticks span{position:absolute;transform:translateX(-50%)}.ticks span:first-child{transform:none}.ticks span:last-child{transform:translateX(-100%)}
.day{padding:16px 0 17px;border-top:1px solid var(--edge)}.day-title{display:flex;justify-content:space-between;gap:12px;flex-wrap:wrap;margin-bottom:9px}
.day-title strong{font-size:15px}.day-stat{color:var(--muted);font-size:12px}
.day-heading{display:flex;gap:10px;flex-wrap:wrap;align-items:center}.zoom-toggle{padding:5px 10px;font-size:12px}
.zoom-box{margin:15px 0 0;padding:12px;border:1px solid #365160;border-radius:8px;background:#0d1820}
.zoom-intro{margin:0 0 12px;color:var(--muted);font-size:12px}
.zoom-period{margin:13px 0 15px;padding-top:11px;border-top:1px solid var(--edge)}
.zoom-period:first-of-type{border-top:0;margin-top:4px;padding-top:0}
.zoom-heading{display:flex;gap:9px;align-items:baseline;justify-content:space-between;margin-bottom:5px;color:#d6e9ef}
.zoom-heading strong{font-size:13px}.zoom-heading span{font-size:11px;color:var(--muted)}
.zoom-box .track{height:32px}.zoom-box .track::after{background:repeating-linear-gradient(to right,transparent 0,transparent calc(33.333% - 1px),#ffffff20 calc(33.333% - 1px),#ffffff20 33.333%)}
.zoom-box .axis{margin-top:5px}.zoom-box .lane{margin:5px 0 7px}
.zoom-help{margin-top:10px;color:var(--muted);font-size:12px}
.lane{margin:7px 0}.track{height:25px;position:relative;overflow:hidden;background:var(--unknown);border-radius:4px}
.track::after{content:"";position:absolute;inset:0;pointer-events:none;background:repeating-linear-gradient(to right,transparent 0,transparent calc(16.666% - 1px),#ffffff25 calc(16.666% - 1px),#ffffff25 16.666%)}
.segment{position:absolute;height:100%;top:0;cursor:pointer}.segment:focus{outline:2px solid white;outline-offset:-2px}
.summary{width:100%;border-collapse:collapse}.summary th,.summary td{text-align:left;border-bottom:1px solid var(--edge);padding:9px;font-variant-numeric:tabular-nums}
.summary th{color:#a9bfc9}.summary a{white-space:nowrap}
.details{min-height:49px;color:#d8e5e9}.detail-title{font-weight:700;margin-bottom:5px}
#message{margin:12px 0;min-height:20px}#message.error{color:#ff8790}.filelinks{display:flex;flex-wrap:wrap;gap:10px}
@media(max-width:680px){header{padding:12px}main{padding:10px}.grid{grid-template-columns:repeat(2,minmax(0,1fr))}.metric b{font-size:17px}.card{padding:12px}}
</style></head><body>
<header><strong>M5Knife</strong><span>Connection History</span><a href="/" style="margin-left:auto">← File Server</a></header>
<main>
<section class="card"><div class="controls">
<label>Show <select id="range"><option value="7">Last 7 days</option><option value="30">Last 30 days</option><option value="all">All days</option></select></label>
<label>From <input id="from" type="date"></label><label>To <input id="to" type="date"></label>
<button id="apply">Apply dates</button><button class="primary" id="reload">Reload logs</button><button id="export" disabled>Export daily summary CSV</button>
</div><p class="tiny muted" style="margin-bottom:0">Chart times are UK local (Europe/London); CSV source timestamps remain UTC. Click a coloured timeline section for details.</p>
<div id="message" role="status">Finding connection logs on the SD card…</div></section>
<section class="card"><div class="grid" id="metrics"><div class="metric"><span class="muted">Monitored</span><b>—</b></div><div class="metric"><span class="muted">Wi-Fi uptime</span><b>—</b></div><div class="metric"><span class="muted">Internet uptime</span><b>—</b></div><div class="metric"><span class="muted">Outages (Wi-Fi / Internet)</span><b>—</b></div></div>
<div class="legend"><span><i class="swatch up"></i> Available</span><span><i class="swatch down"></i> Unavailable</span><span><i class="swatch unknown"></i> Not monitored / unknown</span></div></section>
<section class="card"><h2 style="font-size:18px;margin:0 0 12px">Daily connection timelines</h2><p class="tiny muted" style="margin-top:0">Select <b>Zoom day</b> on any date to expand it into eight 3-hour sections. Short outages are enlarged for visibility in this view.</p><div class="scroll"><div id="timeline" class="plot"></div></div></section>
<section class="card"><h2 style="font-size:17px;margin:0 0 10px">Selected period</h2><div id="details" class="details muted">Select a coloured section of either timeline.</div></section>
<section class="card"><h2 style="font-size:17px;margin:0 0 12px">Daily summary</h2><div style="overflow-x:auto"><table class="summary"><thead><tr><th>Date</th><th>Monitored</th><th>Wi-Fi down</th><th>Internet down</th><th>Outages (Wi-Fi / internet)</th></tr></thead><tbody id="daily"></tbody></table></div></section>
<section class="card"><h2 style="font-size:17px;margin:0 0 10px">Source recordings</h2><p class="muted tiny">Original CSV files remain on the SD card and can be downloaded individually.</p><div id="files" class="filelinks"></div></section>
<p class="tiny muted">Internet reachability is sampled every three seconds, while Wi-Fi link disconnections are captured through device events. Green/red spans are inferred between recorded events and heartbeats; unexplained gaps, stopped sessions and unsynchronised times without a usable clock anchor stay grey. Percentages exclude unknown periods.</p>
</main><script>
'use strict';
const ZONE='Europe/London',MAX_GAP=75*60000;
const fmt=new Intl.DateTimeFormat('en-GB',{timeZone:ZONE,year:'numeric',month:'2-digit',day:'2-digit',hour:'2-digit',minute:'2-digit',second:'2-digit',hourCycle:'h23'});
const $=id=>document.getElementById(id);
let source=[],intervals=[],events=[],dayData=[],expandedKey=null;
function parts(ts){const o={};for(const p of fmt.formatToParts(new Date(ts)))if(p.type!=='literal')o[p.type]=Number(p.value);return o;}
function dateKey(ts){const p=parts(ts);return `${p.year}-${String(p.month).padStart(2,'0')}-${String(p.day).padStart(2,'0')}`;}
function offsetAt(ms){const p=parts(ms);return Date.UTC(p.year,p.month-1,p.day,p.hour%24,p.minute,p.second)-Math.floor(ms/1000)*1000;}
function midnight(key){const [y,m,d]=key.split('-').map(Number);const u=Date.UTC(y,m-1,d);let t=u;for(let i=0;i<4;i++)t=u-offsetAt(t);return t;}
function nextKey(key){const [y,m,d]=key.split('-').map(Number);return new Date(Date.UTC(y,m-1,d+1)).toISOString().slice(0,10);}
function ukHour(key,h){const [y,m,d]=key.split('-').map(Number),target=Date.UTC(y,m-1,d,h);let t=target;for(let i=0;i<5;i++)t=target-offsetAt(t);return t;}
function minutes(ms){if(ms<=0)return '0 sec';if(ms<60000)return (ms<10000?(ms/1000).toFixed(1):String(Math.round(ms/1000)))+' sec';const m=Math.round(ms/60000);return m>=1440?`${(m/1440).toFixed(1)} days`:m>=60?`${Math.floor(m/60)}h ${m%60}m`:`${m} min`;}
function parseCsv(text){const out=[],lines=text.replace(/^\uFEFF/,'').split(/\r?\n/);for(let i=1;i<lines.length;i++){
 const line=lines[i];if(!line.trim())continue;const cells=[],cur={s:'',q:false};for(let j=0;j<line.length;j++){
  const c=line[j];if(c==='"'){if(cur.q&&line[j+1]==='"'){cur.s+='"';j++;}else cur.q=!cur.q;}else if(c===','&&!cur.q){cells.push(cur.s);cur.s='';}else cur.s+=c;
 }cells.push(cur.s);if(cells.length<7)continue;
 const raw=cells[0],t=/^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d(?:\.\d{1,3})?Z$/.test(raw)?Date.parse(raw):NaN;
 out.push({t:Number.isFinite(t)?t:NaN,u:Number(cells[1]),event:cells[2],wifi:cells[3],internet:cells[4],ssid:cells[5],rssi:cells[6],i:i});
 }return out;
}
function normalized(text,name){const rows=parseCsv(text),anchor=rows.find(x=>Number.isFinite(x.t)&&Number.isFinite(x.u));
 if(anchor)for(const r of rows){if(!Number.isFinite(r.t)&&Number.isFinite(r.u)){r.t=anchor.t+(r.u-anchor.u)*1000;r.estimated=true;}}
 return rows.filter(x=>Number.isFinite(x.t)&&x.t>0).map(x=>({...x,file:name}));
}
function compile(files){intervals=[];events=[];for(const file of files){const rows=file.rows.slice().sort((a,b)=>a.t-b.t||a.i-b.i);
 for(const r of rows)if(/^(WIFI_LOST|INTERNET_LOST|WIFI_RESTORED|INTERNET_RESTORED)$/.test(r.event))events.push(r);
 for(let i=0;i+1<rows.length;i++){const a=rows[i],b=rows[i+1],delta=b.t-a.t;
  if(delta<=0||delta>MAX_GAP||a.event==='LOGGER_STOPPED')continue;
  if(a.wifi!=='UP'&&a.wifi!=='DOWN'&&a.internet!=='UP'&&a.internet!=='DOWN')continue;
  intervals.push({a:a.t,b:b.t,wifi:a.wifi,internet:a.internet,file:file.name,estimated:!!(a.estimated||b.estimated)});
 }
 }intervals.sort((a,b)=>a.a-b.a);events.sort((a,b)=>a.t-b.t);}
function buildDays(){const stamps=[...intervals.flatMap(x=>[x.a,x.b-1]),...events.map(x=>x.t)];if(!stamps.length)return [];
 const first=dateKey(stamps.reduce((a,b)=>Math.min(a,b),Infinity)),last=dateKey(stamps.reduce((a,b)=>Math.max(a,b),-Infinity));let k=first,days=[];
 for(let limit=0;k<=last&&limit<800;limit++,k=nextKey(k)){
  const start=midnight(k),end=midnight(nextKey(k));days.push({key:k,start,end,pieces:[],up:[0,0],down:[0,0],covered:[0,0],counts:[0,0]});
 }for(const day of days){for(const s of intervals){const a=Math.max(day.start,s.a),b=Math.min(day.end,s.b);if(b<=a)continue;
  day.pieces.push({...s,a,b});for(let n=0;n<2;n++){const state=n===0?s.wifi:s.internet;if(state==='UP'){day.up[n]+=b-a;day.covered[n]+=b-a;}else if(state==='DOWN'){day.down[n]+=b-a;day.covered[n]+=b-a;}}
 }for(const e of events)if(e.t>=day.start&&e.t<day.end){if(e.event==='WIFI_LOST')day.counts[0]++;if(e.event==='INTERNET_LOST')day.counts[1]++;}
 }return days;
}
function showMessage(s,error=false){$('message').textContent=s;$('message').className=error?'error':'';}
async function loadNames(){let names=[];for(let page=0;page<80;page++){
 const r=await fetch('/history/files?page='+page,{cache:'no-store'});if(!r.ok)throw Error(`Cannot list logs (HTTP ${r.status})`);const data=await r.json();
 names.push(...data.names);if(!data.has_more)break;
 }return [...new Set(names)].sort();}
async function reload(){const btn=$('reload');btn.disabled=true;$('export').disabled=true;$('files').replaceChildren();
 try{showMessage('Reading connection logs…');const names=await loadNames();if(!names.length){source=[];compile([]);dayData=[];render();showMessage('No CONNECT_*.CSV files found on the SD card.');return;}
  const collected=[];const errors=[];for(let i=0;i<names.length;i++){
   showMessage(`Reading ${i+1} of ${names.length}: ${names[i]}`);
   try{const response=await fetch('/history/csv?name='+encodeURIComponent(names[i]),{cache:'no-store'});
    if(!response.ok)throw Error(`HTTP ${response.status}`);
    const text=await response.text();collected.push({name:names[i],rows:normalized(text,names[i])});
   }catch(e){errors.push(names[i]+': '+e.message);}
  }
  source=collected;compile(collected);dayData=buildDays();expandedKey=null;$('range').value='7';$('from').value='';$('to').value='';render();$('export').disabled=!dayData.length;
  showMessage(`Loaded ${collected.length} recording(s), ${events.length} connection changes. ${errors.length?errors.length+' file(s) could not be read.':''}`,!!errors.length);
  if(errors.length)console.warn('Connection history load failures',errors);
 }catch(e){showMessage(e.message,true);}finally{btn.disabled=false;}
}
function selectedDays(){if(!dayData.length)return [];
 const from=$('from').value,to=$('to').value;let days=dayData;
 if(from||to)days=days.filter(d=>(!from||d.key>=from)&&(!to||d.key<=to));
 else if($('range').value!=='all'){const n=Number($('range').value);const end=dayData[dayData.length-1].key;
  const latest=new Date(end+'T12:00:00Z');latest.setUTCDate(latest.getUTCDate()-(n-1));const cut=latest.toISOString().slice(0,10);days=days.filter(d=>d.key>=cut);}
 return days.slice().reverse();}
function durationPct(up,down){const total=up+down;return total?`${(100*up/total).toFixed(2)}%`:'—';}
function infoSegment(s,lane){const down=lane===0?'Wi-Fi':'Internet',state=lane===0?s.wifi:s.internet;
 $('details').replaceChildren();const title=document.createElement('div');title.className='detail-title';title.textContent=`${down}: ${state==='UP'?'available':'unavailable'}`;
 const body=document.createElement('div');body.textContent=`${new Date(s.a).toLocaleString('en-GB',{timeZone:ZONE,fractionalSecondDigits:3})} – ${new Date(s.b).toLocaleString('en-GB',{timeZone:ZONE,fractionalSecondDigits:3})} (${minutes(s.b-s.a)}). Source: ${s.file}${s.estimated?' · time reconstructed from uptime':''}`;
 $('details').append(title,body);
}
function appendTrack(parent,day,lane,start=day.start,end=day.end,zoom=false){
 const row=document.createElement('div');row.className='lane';const label=document.createElement('span');label.textContent=lane===0?'Wi-Fi':'Internet';
 const track=document.createElement('div');track.className='track';track.setAttribute('aria-label',label.textContent+(zoom?' 3-hour':' daily')+' timeline');
 const width=end-start;
 for(const seg of day.pieces){const state=lane===0?seg.wifi:seg.internet;if(state!=='UP'&&state!=='DOWN')continue;
  const a=Math.max(start,seg.a),b=Math.min(end,seg.b);if(b<=a)continue;
  const view={...seg,a,b};const div=document.createElement('div');div.className='segment '+(state==='UP'?'up':'down');
  div.style.left=(100*(a-start)/width)+'%';div.style.width=(100*(b-a)/width)+'%';
  // At three-hour scale, a one-minute outage is only a few pixels wide.
  // Make short outages clickable without changing the underlying timestamps.
  if(zoom&&state==='DOWN')div.style.minWidth='5px';
  const at=t=>new Date(t).toLocaleTimeString('en-GB',{timeZone:ZONE,hour:'2-digit',minute:'2-digit'});
  div.title=`${label.textContent} ${state==='UP'?'up':'down'} ${at(a)}–${at(b)} · ${minutes(b-a)} · ${seg.file}`;
  div.setAttribute('aria-label',div.title);div.tabIndex=0;div.setAttribute('role','button');
  div.addEventListener('click',()=>infoSegment(view,lane));div.addEventListener('keydown',e=>{if(e.key==='Enter'||e.key===' '){e.preventDefault();infoSegment(view,lane);}});
  track.appendChild(div);
 }row.append(label,track);parent.appendChild(row);
}
function addAxis(parent,day,start,end,hours){
 const axis=document.createElement('div');axis.className='axis';const gap=document.createElement('span');const ticks=document.createElement('div');ticks.className='ticks';
 for(const h of hours){const x=document.createElement('span');x.textContent=String(h).padStart(2,'0')+':00';
  const t=h===24?day.end:h===0?day.start:ukHour(day.key,h);
  x.style.left=(100*(t-start)/(end-start))+'%';ticks.appendChild(x);
 }axis.append(gap,ticks);parent.appendChild(axis);
}
function zoomSlots(day){const result=[];
 for(let h=0;h<24;h+=3){const a=h===0?day.start:ukHour(day.key,h),b=h===21?day.end:ukHour(day.key,h+3);
  result.push({startHour:h,endHour:h+3,a,b});
 }return result;
}
function drawZoom(panel,day){
 const zoom=document.createElement('div');zoom.className='zoom-box';zoom.id='zoom-'+day.key;
 const intro=document.createElement('p');intro.className='zoom-intro';intro.textContent='Three hours per section · Wi-Fi and internet shown separately · red = downtime · grey = not monitored';zoom.appendChild(intro);
 for(const slot of zoomSlots(day)){
  const period=document.createElement('div');period.className='zoom-period';
  const heading=document.createElement('div');heading.className='zoom-heading';const name=document.createElement('strong');
  name.textContent=`${String(slot.startHour).padStart(2,'0')}:00 – ${String(slot.endHour).padStart(2,'0')}:00`;
  const duration=document.createElement('span');const actual=(slot.b-slot.a)/3600000;
  duration.textContent=Math.abs(actual-3)>.01?`${actual} elapsed hours (clock change)`:'3-hour window';
  heading.append(name,duration);period.appendChild(heading);
  // The first window of a UK daylight-saving transition can cover 2 or
  // 4 real hours. Don't place misleading 01:00/02:00 tick positions there.
  const normal=Math.abs(slot.b-slot.a-3*3600000)<60000;
  addAxis(period,day,slot.a,slot.b,normal?[slot.startHour,slot.startHour+1,slot.startHour+2,slot.endHour]:[slot.startHour,slot.endHour]);
  appendTrack(period,day,0,slot.a,slot.b,true);appendTrack(period,day,1,slot.a,slot.b,true);
  zoom.appendChild(period);
 }
 const help=document.createElement('p');help.className='zoom-help';help.textContent='Very short red outages have a minimum 5px display width for visibility. Click or tap any coloured section to see its recorded times; the CSV data is unchanged.';
 zoom.appendChild(help);panel.appendChild(zoom);
}
function render(){const days=selectedDays(),chart=$('timeline'),tbody=$('daily');chart.replaceChildren();tbody.replaceChildren();$('files').replaceChildren();
 for(const day of days){const panel=document.createElement('section');panel.className='day';const title=document.createElement('div');title.className='day-title';
 const date=document.createElement('strong');date.textContent=new Date(day.key+'T12:00:00Z').toLocaleDateString('en-GB',{weekday:'long',day:'numeric',month:'long',year:'numeric',timeZone:ZONE});
 const heading=document.createElement('div');heading.className='day-heading';const toggle=document.createElement('button');
 toggle.className='zoom-toggle';toggle.textContent=expandedKey===day.key?'Collapse day':'Zoom day';toggle.setAttribute('aria-expanded',String(expandedKey===day.key));
 toggle.setAttribute('aria-controls','zoom-'+day.key);
 toggle.addEventListener('click',()=>{expandedKey=expandedKey===day.key?null:day.key;render();});
 heading.append(date,toggle);const stat=document.createElement('span');stat.className='day-stat';stat.textContent=`Wi-Fi ${durationPct(day.up[0],day.down[0])} · Internet ${durationPct(day.up[1],day.down[1])}`;
 title.append(heading,stat);panel.appendChild(title);
 addAxis(panel,day,day.start,day.end,[0,4,8,12,16,20,24]);
 appendTrack(panel,day,0);appendTrack(panel,day,1);
 if(expandedKey===day.key)drawZoom(panel,day);
 chart.appendChild(panel);
 const row=document.createElement('tr');for(const val of [day.key,minutes(Math.max(day.covered[0],day.covered[1])),minutes(day.down[0]),minutes(day.down[1]),`${day.counts[0]} / ${day.counts[1]}`]){
  const c=document.createElement('td');c.textContent=val;row.appendChild(c);
 }tbody.appendChild(row);
 }
 if(!days.length){const note=document.createElement('p');note.className='muted';note.textContent='No dated connection data in the selected range.';chart.appendChild(note);}
 const wifiUp=days.reduce((n,d)=>n+d.up[0],0),wifiDown=days.reduce((n,d)=>n+d.down[0],0),internetUp=days.reduce((n,d)=>n+d.up[1],0),internetDown=days.reduce((n,d)=>n+d.down[1],0);
 const totalWifi=days.reduce((n,d)=>n+d.counts[0],0),totalNet=days.reduce((n,d)=>n+d.counts[1],0);
 const stats=[minutes(Math.max(wifiUp+wifiDown,internetUp+internetDown)),durationPct(wifiUp,wifiDown),durationPct(internetUp,internetDown),`${totalWifi} / ${totalNet}`];
 for(const [i,b] of $('metrics').querySelectorAll('b').entries())b.textContent=stats[i];
 for(const f of source){const a=document.createElement('a');a.href='/history/csv?name='+encodeURIComponent(f.name);a.textContent=f.name;a.setAttribute('download',f.name);$('files').appendChild(a);}
}
function exportSummary(){const lines=['date,monitored_minutes,wifi_up_minutes,wifi_down_minutes,internet_up_minutes,internet_down_minutes,wifi_outages,internet_outages'];
 for(const d of selectedDays().slice().reverse()){lines.push([d.key,Math.round(Math.max(d.covered[0],d.covered[1])/60000),Math.round(d.up[0]/60000),Math.round(d.down[0]/60000),Math.round(d.up[1]/60000),Math.round(d.down[1]/60000),d.counts[0],d.counts[1]].join(','));}
 const blob=new Blob([lines.join('\r\n')+'\r\n'],{type:'text/csv'}),url=URL.createObjectURL(blob),a=document.createElement('a');a.href=url;a.download='M5KNIFE_DAILY_SUMMARY.CSV';a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);
}
$('reload').addEventListener('click',reload);$('apply').addEventListener('click',()=>{if($('from').value&&$('to').value&&$('from').value>$('to').value){showMessage('From date must not be after To date.',true);return;}$('range').value='all';render();});
$('range').addEventListener('change',()=>{$('from').value='';$('to').value='';render();});$('export').addEventListener('click',exportSummary);
reload();
</script></body></html>)M5HIST";
