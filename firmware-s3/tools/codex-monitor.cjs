#!/usr/bin/env node
/* S3 JSONL adapter around HachimoDock's unmodified Codex monitor.
 * Reads local activity. Does not send input to Codex or change its settings. */
"use strict";
const path=require("node:path");
const sessions=new Map();
function canonical(value) {
  if (["notification","codex-permission","waiting_user"].includes(value)) return "waiting_user";
  if (["done","complete","completed","attention"].includes(value)) return "done";
  if (["error","failed"].includes(value)) return "error";
  if (["idle","sleeping","sleep"].includes(value)) return "idle";
  return "working";
}
function boundedText(value,points,bytes){
  let result='',size=0,count=0;for(const char of String(value).toWellFormed()){
    const n=Buffer.byteLength(char);if(count>=points||size+n>bytes)break;result+=char;size+=n;count++;
  }return result;
}
function envelope(id,state,event,extra={},now=Date.now()) {
  return {id:String(id).slice(0,120),title:boundedText(extra.sessionTitle||extra.session?.title||"Codex",60,191),
    content:boundedText(extra.display?.content||extra.display?.statusText||extra.display?.text||event||"",160,511),state:canonical(state),updated:now};
}
function output(topic,payload) { process.stdout.write(JSON.stringify({topic,payload})+"\n"); }
function start() {
  const Monitor=require(path.join(__dirname,"../../pc/src-tauri/bridge/agents/codex-log-monitor.js"));
  const monitor=new Monitor({},(id,state,event,extra)=>{
    if (!id || String(event).startsWith("token_usage:")) return;
    const item=envelope(id,state,event,extra); sessions.set(item.id,item);
    while (sessions.size>32) sessions.delete(sessions.keys().next().value);
    output("state/codex",{state:item.state,statusText:item.content});
    publish();
  });
  function publish() {
    const now=Date.now();
    const list=[...sessions.values()].filter(s=>now-s.updated<(s.state==="working"||s.state==="waiting_user" ? 3600000 : 60000))
      .sort((a,b)=>b.updated-a.updated).slice(0,8);
    output("session/current",{agentId:"codex",sessionId:list[0]?.id||"",title:list[0]?.title||"Codex",sessions:list});
  }
  monitor.start();
  const timer=setInterval(publish,5000);
  for(const signal of ["SIGINT","SIGTERM"])process.on(signal,()=>{clearInterval(timer);monitor.stop();process.exit(0);});
}
module.exports={canonical,envelope};
if(require.main===module) start();
