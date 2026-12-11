'use strict';
const fs=require('node:fs'),path=require('node:path'),os=require('node:os');
function decodeKey(s){
 let bits=0,value=0,out=[];for(const c of s.toUpperCase()){
  const n='ABCDEFGHIJKLMNOPQRSTUVWXYZ234567'.indexOf(c);if(n<0)return '';
  value=(value<<5)|n;bits+=5;if(bits>=8){bits-=8;out.push((value>>bits)&255);value&=(1<<bits)-1;}
 }return Buffer.from(out).toString('utf8');
}
function quota(value){
 const reading=value?.reading,u=reading?.usage;
 if(value?.kind!=='present'||!Number.isFinite(u?.percentUsed)||u.percentUsed<0||u.percentUsed>100||u.hasNonZeroIncludedLimit!==true||!Number.isFinite(reading?.readAtMs))return null;
 return {name:'Grok',source:'Grok Bot 本地周额度缓存',observedAt:Math.floor(reading.readAtMs/1000),manualResets:null,
 windows:[{remaining:Math.floor(100-u.percentUsed),resetAt:Number.isFinite(u.nextResetMs)?Math.floor(u.nextResetMs/1000):null}]};
}
function rowsToTasks(roster,cloud,now=Date.now()){
 const tasks=[];
 for(const row of (roster?.rows||[]).slice(0,128)){
  if(typeof row.id!=='string'||!Number.isFinite(row.lastActivityAt)||now-row.lastActivityAt>24*3600000||row.lastActivityAt>now+60000)continue;
  const content=row.lastEntry?.sessionPreview?.text||'';
  tasks.push({id:row.id,title:String(row.name||row.title||'Grok').slice(0,60),
   state:row.awaitingUserResponse===true?'waiting_user':'unknown',
   content:(row.awaitingUserResponse===true?'等待用户回复 / ':'状态未提供 / ')+String(content).slice(0,130),updated:row.lastActivityAt});
 }
 for(const entry of (cloud?.entries||[]).slice(0,128)){
  const i=entry.info,t=i?.updatedAtMs;if(!i||typeof i.bcId!=='string'||!Number.isFinite(t)||now-t>24*3600000||t>now+60000)continue;
  const state=i.status==='finished'?'done':['running','working'].includes(i.status)?'working':['failed','error'].includes(i.status)?'error':'idle';
  tasks.push({id:i.bcId,title:String(i.name||'Grok Cloud Agent').slice(0,60),state,content:'云任务状态 / '+String(i.status||'未提供').slice(0,40),updated:t});
 }
 return tasks;
}
class GrokCache{
 constructor(root=path.join(os.homedir(),'Library/Application Support/Grok Bot/sand-client-persistence')){this.root=root;this.cache=new Map();}
 read(now=Date.now()){
  const blobs=new Map();let files=[];try{files=fs.readdirSync(this.root);}catch{return {quota:null,tasks:[]};}
  for(const file of files){
   if(!file.endsWith('.blob'))continue;const key=decodeKey(file.slice(0,-5));
   if(!/\.(weekly-usage\.cache|roster\.last-roster|cloud-agents\.infos)$/.test(key))continue;
   try{const p=path.join(this.root,file),st=fs.statSync(p);if(st.size>4*1024*1024)continue;
    let cached=this.cache.get(p);if(!cached||cached.mtime!==st.mtimeMs){cached={mtime:st.mtimeMs,value:JSON.parse(fs.readFileSync(p,'utf8')).value};this.cache.set(p,cached);}
    blobs.set(key,cached.value);
   }catch{}
  }
  let q=null,prefix='';for(const [key,value] of blobs)if(key.endsWith('.weekly-usage.cache')){const next=quota(value);if(next&&next.observedAt<=now/1000+60&&(!q||next.observedAt>q.observedAt)){q=next;prefix=key.slice(0,-'.weekly-usage.cache'.length);}}
  if(!prefix)return {quota:null,tasks:[]};
  return {quota:q,tasks:rowsToTasks(blobs.get(prefix+'.roster.last-roster'),blobs.get(prefix+'.cloud-agents.infos'),now)};
 }
}
module.exports={decodeKey,quota,rowsToTasks,GrokCache};
