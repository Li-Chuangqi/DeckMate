#!/usr/bin/env node
'use strict';
// Read lifecycle fields only. Do not forward prompts, responses, paths, tool input or credentials.
const {createHash}=require('node:crypto');
const {deliver}=require('./workbuddy-hook.cjs');
const {NAMES}=require('./agent-catalog.cjs');
const MAP={
 gemini:{SessionStart:'idle',SessionEnd:'idle',BeforeAgent:'working',AfterAgent:'done',BeforeTool:'working',AfterTool:'working'},
 cursor:{sessionStart:'idle',sessionEnd:'idle',beforeSubmitPrompt:'working',postToolUse:'working',postToolUseFailure:'working',afterAgentThought:'working',stop:'done'},
 copilot:{sessionStart:'idle',sessionEnd:'idle',userPromptSubmitted:'working',postToolUse:'working',agentStop:'done',errorOccurred:'error'},
};
function toEvents(agent,payload,eventOverride){
 if(!MAP[agent]||!payload||typeof payload!=='object'||Array.isArray(payload))return [];
 const event=eventOverride||payload.hook_event_name||payload.hookEventName;
 const state=MAP[agent][event];if(!state)return [];
 const raw=payload.session_id||payload.sessionId||payload.conversation_id;
 if(typeof raw!=='string'||!raw||raw.length>512)return [];
 const end=/^sessionend$/i.test(event),id=createHash('sha256').update(agent+'\0'+raw).digest('hex').slice(0,32);
 // Stop errors are explicit terminal failures. A single tool failure is recoverable.
 let status=event==='stop'&&['error','failed'].includes(payload.status)?'error':state;
 if(agent==='copilot'&&event==='errorOccurred'){
  if(typeof payload.recoverable!=='boolean')return [];
  status=payload.recoverable?'working':'error';
 }
 return [{agent,kind:'presence',running:!end,ttl:status==='working'?300:30},
  {agent,id,title:NAMES[agent]+' 会话',state:status,content:end?'会话结束':status==='done'?'本轮回复完成':status==='error'?'会话错误':'本机任务事件'}];
}
function main(){
 let done=false,total=0,chunks=[];const finish=()=>{if(done)return;done=true;process.stdout.write('{}\n');process.exit(0);};
 setTimeout(finish,800);
 process.stdin.on('data',chunk=>{total+=chunk.length;if(total>1024*1024)return finish();chunks.push(chunk);});
 process.stdin.on('error',finish);process.stdin.on('end',()=>{
  try{const events=toEvents(process.argv[2],JSON.parse(Buffer.concat(chunks).toString('utf8')),process.argv[3]);
   const next=()=>{const event=events.shift();if(event)deliver(event,next);else finish();};next();
  }catch{finish();}
 });
}
module.exports={toEvents,MAP};if(require.main===module)main();
