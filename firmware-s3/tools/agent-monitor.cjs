#!/usr/bin/env node
'use strict';
const fs=require('node:fs'),path=require('node:path'),os=require('node:os');
const {createHash}=require('node:crypto');
function taskKey(agent,id){const key=agent+':'+String(id);return Buffer.byteLength(key)<=120?key:agent+':'+createHash('sha256').update(String(id)).digest('hex');}
const {canonical,envelope}=require('./codex-monitor.cjs');
const {GrokCache}=require('./grok-cache.cjs');
const {LiveQuotaReader}=require('./codex-live-quota.cjs');
const {currentQuota}=require('./quota-freshness.cjs');
const {PresenceReader}=require('./agent-presence.cjs');
const {PROVIDERS,NAMES}=require('./agent-catalog.cjs');
const {resolvePresence,sessionPacket,presentTasks}=require('./agent-routing.cjs');
const HOME=os.homedir(),STATE=path.join(HOME,'.config/hachimodock-s3');
function validWindow(w){
  if(!w||!Number.isFinite(w.used_percent)||w.used_percent<0||w.used_percent>100)return null;
  return {remaining:Math.floor(100-w.used_percent),resetAt:Number.isSafeInteger(w.resets_at)?w.resets_at:null};
}
function quotaFromRow(row){
  const p=row?.payload,r=p?.rate_limits,t=Date.parse(row?.timestamp);
  if(row?.type!=='event_msg'||p?.type!=='token_count'||!r||r.limit_id&&r.limit_id!=='codex'||!Number.isFinite(t))return null;
  const windows=[validWindow(r.primary),validWindow(r.secondary)];
  if(!windows.some(Boolean))return null;
  return {name:'Codex',source:'Codex 本地额度记录',observedAt:Math.floor(t/1000),windows,manualResets:null};
}
function readJSON(file,fallback){try{return JSON.parse(fs.readFileSync(file,'utf8'));}catch{return fallback;}}
function recentFiles(root,depth=0){
  if(depth>4)return [];
  try{return fs.readdirSync(root,{withFileTypes:true}).flatMap(d=>d.isDirectory()?recentFiles(path.join(root,d.name),depth+1):d.name.endsWith('.jsonl')?[path.join(root,d.name)]:[]);}catch{return [];}
}
class QuotaReader{
  constructor(root=path.join(HOME,'.codex/sessions')){this.root=root;this.cache=new Map();this.best=null;this.discovered=0;this.files=[];}
  read(now=Date.now()){
    if(now-this.discovered>15000){this.discovered=now;this.files=recentFiles(this.root).map(f=>{try{return {f,t:fs.statSync(f).mtimeMs};}catch{return {f,t:0};}}).sort((a,b)=>b.t-a.t).slice(0,6).map(x=>x.f);}
    for(const file of this.files){try{
      const stat=fs.statSync(file),old=this.cache.get(file);if(old===stat.mtimeMs)continue;
      this.cache.set(file,stat.mtimeMs);let fd;
      try{fd=fs.openSync(file,'r');const size=Math.min(stat.size,2*1024*1024),buf=Buffer.alloc(size),offset=stat.size-size;fs.readSync(fd,buf,0,size,offset);
        let lines=buf.toString('utf8').split('\n');if(offset)lines.shift();
        for(let i=lines.length-1;i>=0;i--){try{const q=quotaFromRow(JSON.parse(lines[i]));if(q&&q.observedAt<=now/1000+60&&(!this.best||q.observedAt>this.best.observedAt)){this.best=q;break;}}catch{}}
      }finally{if(fd!==undefined)fs.closeSync(fd);}
    }catch{}}
    return this.best;
  }
}
class TaskStore{
  constructor(){this.tasks=new Map();this.notice=null;this.sequence=0;}
  put(agent,id,state,event,extra={},now=Date.now()){
    if(!PROVIDERS.includes(agent)||!id||/process\.|token_usage:|token_count/.test(event))return;
    const item={...envelope(id,state,event,{...extra,sessionTitle:extra.sessionTitle||extra.session?.title||NAMES[agent]},now),agent:NAMES[agent]};
    item.id=taskKey(agent,id);
    if(state==='unknown')item.state='unknown';
    if(!['working','waiting_user','done','error','idle','unknown'].includes(item.state))return;
    const prev=this.tasks.get(item.id);
    // Only observed transitions produce alerts; replayed history never beeps.
    if(prev&&['working','waiting_user'].includes(prev.state)&&['done','error'].includes(item.state)){
      this.notice={noticeId:String(now)+'-'+(++this.sequence),notice:item.agent+' / '+(item.state==='done'?'已完成':'失败')+' / '+item.title,at:now};
    }
    this.tasks.set(item.id,item);
    while(this.tasks.size>128)this.tasks.delete(this.tasks.keys().next().value);
  }
  list(now=Date.now(),opened=null){
    const sorted=(opened?presentTasks([...this.tasks.values()],opened):[...this.tasks.values()]).filter(t=>now-t.updated<(['working','waiting_user'].includes(t.state)?3600000:24*3600000))
      .sort((a,b)=>Number(['working','waiting_user'].includes(b.state))-Number(['working','waiting_user'].includes(a.state))||b.updated-a.updated);
    const primary=[],seen=new Set();
    for(const task of sorted)if(!seen.has(task.agent)){seen.add(task.agent);primary.push(task);}
    return [...primary,...sorted.filter(t=>!primary.includes(t))].slice(0,40);
  }
}
function start(){
  const store=new TaskStore(),quota=new LiveQuotaReader(),grok=new GrokCache(),presence=new PresenceReader(),tokens={},monitors=[];
  for(const agent of ['codex','claude','antigravity']){
    try{
      const Monitor=require(path.join(__dirname,'../../pc/src-tauri/bridge/agents',agent+'-log-monitor.js'));
      const m=new Monitor({},(id,state,event,extra={})=>{
        if(Number.isFinite(extra.dailyTokenUsage?.totalTokens))tokens[agent]=extra.dailyTokenUsage.totalTokens;
        // A reply in progress is not a completed task.
        if(agent==='codex'&&canonical(state)==='done'&&!String(event).includes('task_complete'))return;
        store.put(agent,id,state,String(event),extra);
      });m.start();monitors.push(m);
    }catch(e){process.stderr.write(agent+' monitor unavailable: '+e.name+'\n');}
  }
  try{
    const {startDshMonitor}=require('../../pc/src-tauri/bridge/agents/dsh-status-monitor.js');
    monitors.push(startDshMonitor({onState:p=>store.put('deepseek-harness',p.sessionId,p.state==='stopped'?'idle':p.state,'dsh:'+p.rawState,p,p.tsMs)}));
  }catch(e){process.stderr.write('DSH monitor unavailable: '+e.name+'\n');}

  for(const [agent,file,startFn] of [['hermes','hermes-monitor.js','startHermesMonitor'],['mimo','mimo-desktop-monitor.js','startMimoDesktopMonitor']]){
    try{
      const startMonitor=require(path.join(__dirname,'../../pc/src-tauri/bridge/agents',file))[startFn];
      monitors.push(startMonitor({onState:p=>store.put(agent,p.session_id,canonical(p.state),String(p.event),{sessionTitle:p.session_title||p.display_title||NAMES[agent]})}));
    }catch(e){process.stderr.write(agent+' monitor unavailable: '+e.name+'\n');}
  }
  function publish(){
    const now=Date.now(),external=readJSON(path.join(STATE,'agent-events.json'),{});
    presence.refresh(now);const opened=resolvePresence(presence.read(now),external.presences,now);
    for(const t of external.tasks||[]){
      if(!PROVIDERS.includes(t.agent)||!Number.isFinite(t.updated)||now-t.updated>24*3600000||t.updated>now+60000)continue;
      const id=taskKey(t.agent,t.id),prev=store.tasks.get(id);
      if(!prev||t.updated>prev.updated)store.put(t.agent,t.id,t.state,'external:'+t.state,{sessionTitle:t.title,display:{content:t.content||''}},t.updated);
    }
    const grokData=grok.read(now);
    for(const t of grokData.tasks){
      const prev=store.tasks.get(taskKey('grok',t.id));
      if(!prev||t.updated>prev.updated)store.put('grok',t.id,t.state,'grok-cache',{sessionTitle:t.title,display:{content:t.content}},t.updated);
    }
    const q=currentQuota(quota.read(now),now),providers=PROVIDERS.map(agent=>{
      const ext=external.quotas?.[agent];
      const base=agent==='codex'&&q?q:agent==='grok'&&grokData.quota?currentQuota(grokData.quota,now):{name:NAMES[agent],source:'额度未提供',windows:[],manualResets:null};
      const result={...base,tokensToday:tokens[agent]??null,appRunning:opened[agent]};
      if(ext&&Number.isFinite(ext.observedAt)&&now/1000-ext.observedAt<24*3600){
        if(agent!=='codex'){
          result.manualResets=Number.isInteger(ext.manualResets)&&ext.manualResets>=0?ext.manualResets:null;
          if(ext.windows?.length)Object.assign(result,currentQuota({...ext,name:NAMES[agent],source:'外部额度数据'},now));
        }
      }
      return result;
    });
    const list=store.list(now,opened);
    const observed=new Set(store.list(now).map(t=>t.agent));
    process.stdout.write(JSON.stringify({topic:'agents/status',payload:{known:presence.known(now),agents:PROVIDERS.map(id=>({id,appRunning:opened[id],taskObserved:observed.has(NAMES[id]),quotaObserved:providers.find(p=>p.name===NAMES[id]).windows.some(w=>w&&Number.isFinite(w.remaining))}))}})+'\n');
    process.stdout.write(JSON.stringify(sessionPacket(list))+'\n');
    const notice=store.notice&&now-store.notice.at<15000?{noticeId:store.notice.noticeId,notice:store.notice.notice}:{};
    process.stdout.write(JSON.stringify({topic:'dashboard/update',payload:{epoch:Math.floor(now/1000),providers:providers.filter(p=>p.appRunning===true),presenceKnown:presence.known(now)||Object.values(opened).some(v=>v===true),...notice}})+'\n');
  }
  publish();const timer=setInterval(publish,3000);
  for(const signal of ['SIGINT','SIGTERM'])process.on(signal,()=>{clearInterval(timer);quota.stop();presence.stop();for(const m of monitors)m.stop();process.exit(0);});
}
module.exports={PROVIDERS,validWindow,quotaFromRow,QuotaReader,TaskStore};
if(require.main===module)start();
