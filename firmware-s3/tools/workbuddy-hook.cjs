#!/usr/bin/env node
'use strict';
// Observational only. Never submit a prompt or approve/deny a tool request.
const fs=require('node:fs'),path=require('node:path'),os=require('node:os'),http=require('node:http');
const {createHash}=require('node:crypto');
const {stateForHook}=require('../../pc/src-tauri/bridge/hooks/workbuddy-pet-manager-hook.js');
function toEvent(payload,options){
 const state=stateForHook(payload,options);if(!state)return null;
 const phase=state.state==='sleeping'?'idle':state.state;
 if(!['working','waiting_user','done','error','idle'].includes(phase))return null;
 const bounded=(s,n)=>Array.from(String(s||'')).slice(0,n).join('');
 return {agent:'workbuddy',id:createHash('sha256').update(state.session_id).digest('hex').slice(0,32),
  title:bounded(state.session_title||'WorkBuddy 会话',60),state:phase,content:bounded(state.display_content,160)};
}
function deliver(event,done){
 let config;
 try{
  const file=path.join(os.homedir(),'.config/hachimodock-s3/controller.json');
  const stat=fs.lstatSync(file);if(!stat.isFile()||stat.isSymbolicLink()||(stat.mode&0o077)||stat.uid!==process.getuid())return done();
  const fd=fs.openSync(file,fs.constants.O_RDONLY|fs.constants.O_NOFOLLOW);
  try{if(fs.fstatSync(fd).size>4096)return done();config=JSON.parse(fs.readFileSync(fd,'utf8'));}finally{fs.closeSync(fd);}
  const url=new URL(config.url);if(url.origin!=='http://127.0.0.1:21347'||url.pathname!=='/')return done();
  const token=url.hash.slice(1);if(!/^[A-Za-z0-9_-]{20,128}$/.test(token))return done();
  const body=JSON.stringify(event);
  const req=http.request({hostname:'127.0.0.1',port:21347,path:'/api/agent-event',method:'POST',headers:{'Content-Type':'application/json','Content-Length':Buffer.byteLength(body),'X-Hachi-Token':token}},res=>{res.resume();res.on('end',done);res.on('error',done);});
  req.setTimeout(250,()=>req.destroy());req.on('error',done);req.end(body);
 }catch{done();}
}
function main(){
 let finished=false,chunks=[],bytes=0;
 const done=()=>{if(finished)return;finished=true;process.stdout.write('{}\n');process.exit(0);};
 setTimeout(done,800);
 process.stdin.on('data',chunk=>{bytes+=chunk.length;if(bytes>1024*1024)return done();chunks.push(chunk);});
 process.stdin.on('error',done);process.stdin.on('end',()=>{
  try{const event=toEvent(JSON.parse(Buffer.concat(chunks).toString('utf8')));if(event)deliver(event,done);else done();}catch{done();}
 });
}
module.exports={toEvent,deliver};if(require.main===module)main();
