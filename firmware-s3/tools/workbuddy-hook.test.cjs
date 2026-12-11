'use strict';
const test=require('node:test'),assert=require('node:assert/strict'),fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const {toEvent}=require('./workbuddy-hook.cjs');
const {install,EVENTS}=require('./install-workbuddy.cjs');
const {PROVIDERS,TaskStore}=require('./agent-monitor.cjs');
test('panel preserves the original local agent ids',()=>assert.deepEqual(PROVIDERS.slice(0,6),['codex','workbuddy','grok','deepseek-harness','muse','claude']));
test('WorkBuddy lifecycle and privacy survive the bounded event bridge',()=>{
 const root=fs.mkdtempSync(path.join(os.tmpdir(),'agent-deck-workbuddy-'));
 try{
  const options={home:root,env:{HOME:root}};
  const base={session_id:'local-session-1',session_title:'测试任务',prompt:'hi api_key=sk-abcdefghijklmnopqrst',tool_input:{secret:'DO_NOT_FORWARD'}};
  for(const [hook,state] of [['UserPromptSubmit','working'],['PermissionRequest','waiting_user'],['Stop','done'],['StopFailure','error'],['SessionEnd','idle']]){
   const e=toEvent({...base,hook_event_name:hook},options);assert.equal(e.agent,'workbuddy');assert.equal(e.state,state);
   assert.equal(e.id.length,32);assert.ok(!JSON.stringify(e).includes('DO_NOT_FORWARD'));assert.ok(!JSON.stringify(e).includes('sk-abcdefghijklmnopqrst'));
  }
  assert.equal(toEvent({...base,hook_event_name:'Unknown'},options),null);
 }finally{fs.rmSync(root,{recursive:true,force:true});}
});
test('WorkBuddy completion is notified only after observed work',()=>{
 const s=new TaskStore();s.put('workbuddy','a','done','Stop',{},1000);assert.equal(s.notice,null);
 s.put('workbuddy','a','working','UserPromptSubmit',{},2000);s.put('workbuddy','a','done','Stop',{},3000);assert.match(s.notice.notice,/WorkBuddy/);
 s.put('deepseek','x','working','external',{},4000);assert.equal(s.tasks.size,1);
});
test('installer preserves settings and other hooks, is idempotent and respects disableAllHooks',()=>{
 const root=fs.mkdtempSync(path.join(os.tmpdir(),'agent-deck-install-'));
 try{
  const p=path.join(root,'settings.json');const original=JSON.stringify({custom:{keep:true},hooks:{Stop:[{hooks:[{type:'command',command:'existing-hook'}]}]}});fs.writeFileSync(p,original);
  assert.equal(install(root).updated,true);let v=JSON.parse(fs.readFileSync(p));assert.equal(v.custom.keep,true);assert.equal(v.hooks.Stop.length,2);
  assert.equal(fs.readFileSync(p+'.agent-deck-backup','utf8'),original);assert.equal(install(root).updated,false);
  for(const event of EVENTS)assert.ok(v.hooks[event].some(x=>x.hooks.some(h=>h.command.includes('agent-deck-workbuddy-hook'))));
  fs.writeFileSync(p,JSON.stringify({disableAllHooks:true}));assert.equal(install(root).disabled,true);assert.deepEqual(JSON.parse(fs.readFileSync(p)),{disableAllHooks:true});
 }finally{fs.rmSync(root,{recursive:true,force:true});}
});
