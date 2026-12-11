"use strict";
const test=require("node:test");
const assert=require("node:assert/strict");
const {canonical,envelope}=require("./codex-monitor.cjs");
test("Codex monitor states retain work, permission and terminal semantics",()=>{
  for(const s of ["thinking","tool_running","juggling","speaking"])assert.equal(canonical(s),"working");
  assert.equal(canonical("codex-permission"),"waiting_user");
  assert.equal(canonical("completed"),"done");
  assert.equal(canonical("attention"),"done");
  assert.equal(canonical("failed"),"error");
});
test("real upstream task-complete events show final text and completed state",()=>{
  const Monitor=require("../../pc/src-tauri/bridge/agents/codex-log-monitor.js");
  const seen=[];
  const monitor=new Monitor({SESSION_INDEX_PATH:""},(id,state,event,extra)=>seen.push(envelope(id,state,event,extra,123)));
  monitor.getIndexedTitle=()=>"适配测试";
  const entry=monitor.createEntry("codex:port-test",0,false);
  monitor.processLine(JSON.stringify({type:"event_msg",payload:{type:"task_complete",last_agent_message:"移植完成"}}),entry);
  assert.equal(seen.at(-1).state,"done");
  assert.equal(seen.at(-1).content,"移植完成");
});
test("only bounded display fields enter the USB payload",()=>{
  const item=envelope("s","thinking","event",{sessionTitle:"测试",display:{statusText:"思考中"},
    messages:{secret:"must not enter wire"},session:{cwd:"must not enter wire"}},123);
  assert.deepEqual(item,{id:"s",title:"测试",content:"思考中",state:"working",updated:123});
});
