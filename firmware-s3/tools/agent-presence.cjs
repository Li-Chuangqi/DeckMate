'use strict';
const path=require('node:path');
const {execFile}=require('node:child_process');
const {PROVIDERS}=require('./agent-catalog.cjs');
function parsePresence(raw){
  const value=JSON.parse(raw);
  if(value?.known!==true||!value.agents||PROVIDERS.some(id=>!(id in value.agents)||!(value.agents[id]===null||typeof value.agents[id]==='boolean')))throw new Error('invalid_presence');
  return Object.fromEntries(PROVIDERS.map(id=>[id,value.agents[id]]));
}
class PresenceReader{
  constructor({execute=execFile,helper=path.join(__dirname,'../build/host-tools/agent-presence')}={}){
    this.execute=execute;this.helper=helper;this.snapshot=null;this.observedAt=0;this.pending=false;this.closed=false;this.child=null;
  }
  refresh(now=Date.now()){
    if(this.pending||this.closed)return;
    this.pending=true;
    this.child=this.execute(this.helper,[path.join(__dirname,'agents/catalog.json')],{timeout:2500,maxBuffer:16384},(error,stdout)=>{
      this.pending=false;if(this.closed)return;
      try{if(error)throw error;this.snapshot=parsePresence(stdout);this.observedAt=now;}
      catch{this.snapshot=null;}
    });
  }
  read(now=Date.now()){
    const valid=this.snapshot&&now>=this.observedAt&&now-this.observedAt<=10000;
    return Object.fromEntries(PROVIDERS.map(id=>[id,valid?this.snapshot[id]:null]));
  }
  known(now=Date.now()){return !!this.snapshot&&now>=this.observedAt&&now-this.observedAt<=10000;}
  stop(){this.closed=true;this.child?.kill?.();}
}
module.exports={parsePresence,PresenceReader};
