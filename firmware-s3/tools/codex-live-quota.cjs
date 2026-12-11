'use strict';
// Read-only app-server RPCs. No prompts, model calls, login or reset requests.
const fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {spawn}=require('node:child_process');
function quotaFromResponse(value,now=Date.now()){
  const buckets=value?.rateLimitsByLimitId;
  const rate=buckets?buckets.codex:value?.rateLimits;
  if(!rate||rate.limitId&&rate.limitId!=='codex')return null;
  const window=w=>w&&Number.isFinite(w.usedPercent)&&w.usedPercent>=0&&w.usedPercent<=100?{
    remaining:Math.floor(100-w.usedPercent),resetAt:Number.isSafeInteger(w.resetsAt)?w.resetsAt:null,
    windowDurationMins:Number.isSafeInteger(w.windowDurationMins)?w.windowDurationMins:null
  }:null;
  const windows=[window(rate.primary),window(rate.secondary)];
  const count=value.rateLimitResetCredits?.availableCount;
  return {name:'Codex',source:'Codex 实时额度',observedAt:Math.floor(now/1000),windows,
    manualResets:Number.isSafeInteger(count)&&count>=0?count:null};
}
function executable(){
  const candidates=['/Applications/ChatGPT.app/Contents/Resources/codex-cli/CodexCLI.app/Contents/MacOS/codex',
    '/Applications/Codex.app/Contents/Resources/codex',...(process.env.PATH||'').split(path.delimiter).map(p=>path.join(p,'codex'))];
  return candidates.find(p=>{try{fs.accessSync(p,fs.constants.X_OK);return true;}catch{return false;}});
}
function queryQuota(binary=executable(),{spawnProcess=spawn,timeoutMs=20000,signal}={}){
  if(!binary)return Promise.reject(new Error('quota_cli_unavailable'));
  return new Promise((resolve,reject)=>{
    // Use the bridge's known workspace: home-level routing discovery can time out.
    const child=spawnProcess(binary,['app-server'],{cwd:path.resolve(__dirname,'..'),stdio:['pipe','pipe','ignore']});
    let pending='',settled=false;
    const finish=(error,value)=>{
      if(settled)return;settled=true;clearTimeout(timer);signal?.removeEventListener('abort',abort);child.kill();
      error?reject(new Error(error)):resolve(value);
    };
    const send=row=>{if(!settled)child.stdin.write(JSON.stringify(row)+'\n');};
    const timer=setTimeout(()=>finish('quota_timeout'),timeoutMs);timer.unref?.();
    const abort=()=>finish('quota_cancelled');
    child.on('error',()=>finish('quota_cli_error'));
    child.on('exit',()=>finish('quota_cli_exit'));
    child.stdin.on('error',()=>finish('quota_pipe_error'));
    child.stdout.on('data',data=>{
      pending+=data.toString('utf8');if(Buffer.byteLength(pending)>1024*1024)return finish('quota_response_budget');
      let index;while(!settled&&(index=pending.indexOf('\n'))>=0){
        const line=pending.slice(0,index);pending=pending.slice(index+1);let row;
        try{row=JSON.parse(line);}catch{continue;}
        if(![1,2].includes(row.id))continue;
        if(row.error)return finish('quota_read_failed');
        if(row.id===1){send({method:'initialized'});send({id:2,method:'account/rateLimits/read',params:{}});}
        if(row.id===2){
          // The service resolves current auth for this read. Account IDs and all
          // other auth metadata stay in the host; only quota fields leave it.
          if(typeof row.result?.accountId!=='string'||!row.result.accountId)return finish('quota_account_unavailable');
          const quota=quotaFromResponse(row.result);if(!quota)return finish('quota_unavailable');
          finish(null,quota);
        }
      }
    });
    if(signal?.aborted)return abort();signal?.addEventListener('abort',abort,{once:true});
    send({id:1,method:'initialize',params:{clientInfo:{name:'agent-deck-quota',version:'0.6.3'},
      capabilities:{experimentalApi:true,explicitGatewayOauth:true}}});
  });
}
class LiveQuotaReader{
  constructor(query=signal=>queryQuota(undefined,{signal})){this.query=query;this.value=null;this.next=0;this.pending=null;this.stopped=false;this.abort=null;}
  read(now=Date.now()){
    if(!this.stopped&&!this.pending&&now>=this.next){
      this.next=now+60000;
      this.abort=new AbortController();
      this.pending=this.query(this.abort.signal).then(value=>{if(!this.stopped)this.value=value;},()=>{
        // Never replace an account-scoped failure with another chat's cached quota.
        this.value=null;
      }).finally(()=>{this.pending=null;});
    }
    return this.value;
  }
  stop(){this.stopped=true;this.abort?.abort();}
}
module.exports={quotaFromResponse,queryQuota,LiveQuotaReader};
