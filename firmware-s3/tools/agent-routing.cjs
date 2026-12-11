'use strict';
const {CATALOG,NAMES}=require('./agent-catalog.cjs');
// Expiring, explicit producer leases let CLI wrappers / IDE extensions report presence.
// A browser tab or VS Code alone never proves that a specific agent is running.
function resolvePresence(opened,leases={},now=Date.now()){
 return Object.fromEntries(CATALOG.map(a=>{
  const lease=leases[a.id],age=now/1000-lease?.observedAt;
  const fresh=Number.isFinite(age)&&age>=-5&&age<=Math.min(300,lease.ttl||0)&&typeof lease.running==='boolean';
  return [a.id,opened[a.id]===true?true:fresh?lease.running:opened[a.id]??null];
 }));
}
function sessionPacket(tasks){
 const packet={topic:'session/current',payload:{agentId:'multi',sessions:[]}};
 for(const task of tasks){
  // Reserve every provider's identity/title/state before spending bytes on detail.
  const item={...task,content:''};packet.payload.sessions.push(item);
  if(Buffer.byteLength(JSON.stringify(packet))>30000){packet.payload.sessions.pop();break;}
 }
 for(let i=0;i<packet.payload.sessions.length;i++){
  const item=packet.payload.sessions[i];item.content=tasks[i].content;
  if(Buffer.byteLength(JSON.stringify(packet))>30000)item.content='';
 }
 return packet;
}
function presentTasks(tasks,opened){return tasks.filter(t=>opened[CATALOG.find(a=>a.name===t.agent)?.id]===true);}
module.exports={resolvePresence,sessionPacket,presentTasks};
