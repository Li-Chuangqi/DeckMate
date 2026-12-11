'use strict';
const test=require('node:test'),assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path'),os=require('node:os');
const {CATALOG,PROVIDERS,NAMES}=require('./agent-catalog.cjs');
const {TaskStore}=require('./agent-monitor.cjs');
const {resolvePresence,sessionPacket}=require('./agent-routing.cjs');
const {toEvents}=require('./agent-hook.cjs');
const {install}=require('./install-agent-hooks.cjs');
const {parsePresence,PresenceReader}=require('./agent-presence.cjs');
test('40 stable unique ids, byte-safe names and nonempty packed masks',()=>{
 assert.equal(PROVIDERS.length,40);assert.equal(new Set(PROVIDERS).size,40);assert.equal(new Set(Object.values(NAMES)).size,40);
 const names=fs.readFileSync(path.join(__dirname,'../main/agent_names.inc'),'utf8');
 for(const a of CATALOG){assert.ok(Buffer.byteLength(a.name)<24);assert.ok(names.includes(JSON.stringify(a.name)));
  const mask=fs.readFileSync(path.join(__dirname,'agents/masks',a.id+'.a4'));assert.equal(mask.length,648);assert.ok(mask.some(v=>v!==0));}
});
test('unobservable cloud/plugin entries do not poison a valid native snapshot',()=>{
 const agents=Object.fromEntries(PROVIDERS.map(id=>[id,null]));agents.codex=true;
 assert.deepEqual(parsePresence(JSON.stringify({known:true,agents})),agents);
 let cb;const p=new PresenceReader({execute:(_h,_a,_o,callback)=>{cb=callback;return {};}});
 p.refresh(1000);cb(null,JSON.stringify({known:true,agents}));assert.equal(p.known(2000),true);assert.equal(p.read(2000).cline,null);assert.equal(p.known(12000),false);
});
test('explicit producer leases expire; a task history is never application presence',()=>{
 const opened={codex:true,cline:null,copilot:false};
 const leases={cline:{running:true,ttl:30,observedAt:100},copilot:{running:true,ttl:30,observedAt:100}};
 assert.equal(resolvePresence(opened,leases,110000).cline,true);assert.equal(resolvePresence(opened,leases,110000).copilot,true);
 assert.equal(resolvePresence(opened,leases,131000).cline,null);assert.equal(resolvePresence(opened,leases,131000).copilot,false);
 leases.codex={running:false,ttl:30,observedAt:100};assert.equal(resolvePresence(opened,leases,110000).codex,true);
});
test('40 providers remain represented and worst-case Unicode fits the device packet',()=>{
 const s=new TaskStore();for(const id of PROVIDERS)s.put(id,'a','working','external',{sessionTitle:'任'.repeat(60),display:{content:'😀'.repeat(160)}},1000);
 for(let i=0;i<60;i++)s.put('codex','b'+i,'working','external',{},2000+i);
 const tasks=s.list(3000);assert.equal(tasks.length,40);assert.equal(new Set(tasks.map(t=>t.agent)).size,40);
 const packet=sessionPacket(tasks);assert.equal(packet.payload.sessions.length,40);assert.ok(Buffer.byteLength(JSON.stringify(packet))<=30000);
 const opened=Object.fromEntries(PROVIDERS.map(id=>[id,id==='pi']));assert.equal(s.list(3000,opened).length,1);
});
test('hooks report lifecycle only and never approve permissions or expose prompts',()=>{
 for(const [agent,start,stop,key] of [['gemini','BeforeAgent','AfterAgent','session_id'],['cursor','beforeSubmitPrompt','stop','conversation_id'],['copilot','userPromptSubmitted','agentStop','sessionId']]){
  const p={[key]:'secret-session',prompt:'sk-secret',tool_input:{token:'private'}};
  const before=toEvents(agent,p,start),after=toEvents(agent,p,stop);
  assert.equal(before[1].state,'working');assert.equal(after[1].state,'done');assert.equal(before[1].id,after[1].id);
  const raw=JSON.stringify(before);assert.ok(!/sk-secret|secret-session|private|permission|decision/.test(raw));
  assert.deepEqual(toEvents(agent,p,'PermissionRequest'),[]);assert.deepEqual(toEvents(agent,{},start),[]);
 }
 assert.equal(toEvents('cursor',{conversation_id:'x',status:'error'},'stop')[1].state,'error');
 assert.equal(toEvents('copilot',{sessionId:'x',recoverable:true},'errorOccurred')[1].state,'working');
 assert.equal(toEvents('copilot',{sessionId:'x',recoverable:false},'errorOccurred')[1].state,'error');
 assert.deepEqual(toEvents('copilot',{sessionId:'x'},'errorOccurred'),[]);
});
test('hook settings preserve other hooks, back up, update idempotently and respect disabled settings',()=>{
 const home=fs.mkdtempSync(path.join(os.tmpdir(),'agent-catalog-'));
 try{for(const agent of ['gemini','cursor','copilot']){
  const dir=path.join(home,'.'+agent);fs.mkdirSync(dir);const file=path.join(dir,agent==='gemini'?'settings.json':agent==='cursor'?'hooks.json':'hooks/agent-deck.json');fs.mkdirSync(path.dirname(file),{recursive:true});
  const original=JSON.stringify({version:1,custom:true,hooks:{existing:[{command:'keep'}]}});fs.writeFileSync(file,original);
  assert.equal(install(agent,home).updated,true);assert.equal(install(agent,home).updated,false);assert.equal(fs.readFileSync(file+'.agent-deck-backup','utf8'),original);
  const config=JSON.parse(fs.readFileSync(file));assert.equal(config.custom,true);assert.equal(config.hooks.existing[0].command,'keep');
  assert.equal(config.hooks.preToolUse,undefined);assert.equal(config.hooks.PermissionRequest,undefined);
  fs.writeFileSync(file,JSON.stringify({disableAllHooks:true}));assert.equal(install(agent,home).reason,'disabled');
 }}finally{fs.rmSync(home,{recursive:true,force:true});}
});
test('Unicode task ids and emoji titles remain distinct and valid on the UTF-8 device wire',()=>{
 const s=new TaskStore();for(const tail of ['一','二'])s.put('gemini','任'.repeat(99)+tail,'working','external',{sessionTitle:'x'.repeat(59)+'😀',display:{content:'😀'.repeat(159)+'\ud800'}},1000);
 const tasks=s.list(2000);assert.equal(tasks.length,2);assert.notEqual(tasks[0].id,tasks[1].id);
 for(const t of tasks){assert.ok(Buffer.byteLength(t.id)<128);assert.ok(Buffer.byteLength(t.title)<192);assert.ok(Buffer.byteLength(t.content)<512);assert.equal(t.title.endsWith('😀'),true);assert.equal(t.title.isWellFormed(),true);assert.equal(t.content.isWellFormed(),true);}
});
