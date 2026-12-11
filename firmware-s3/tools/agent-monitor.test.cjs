'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const {quotaFromRow,TaskStore}=require('./agent-monitor.cjs');
test('subscription percentages remain percentages; manual resets stay unknown',()=>{
 const row={type:'event_msg',timestamp:'2026-12-03T12:00:00Z',payload:{type:'token_count',rate_limits:{limit_id:'codex',primary:{used_percent:23.5,resets_at:1796308423},secondary:{used_percent:10,resets_at:1796895223}}}};
 const q=quotaFromRow(row);assert.equal(q.windows[0].remaining,76);assert.equal(q.windows[1].remaining,90);assert.equal(q.manualResets,null);
 row.payload.rate_limits.primary.used_percent=-1;assert.equal(quotaFromRow(row).windows[0],null);
 row.payload.rate_limits.limit_id='other';assert.equal(quotaFromRow(row),null);
});
test('replayed completions never alert; actual transition alerts once',()=>{
 const s=new TaskStore();s.put('codex','a','done','task_complete',{},1000);assert.equal(s.notice,null);
 s.put('codex','a','working','task_started',{},2000);s.put('codex','a','done','task_complete',{},3000);assert.ok(s.notice);
 const id=s.notice.noticeId;s.put('codex','a','done','task_complete',{},4000);assert.equal(s.notice.noticeId,id);
 s.put('workbuddy','b','working','workbuddy:user_message',{},5000);assert.equal(s.list(6000)[0].agent,'WorkBuddy');
 s.put('workbuddy','b','done','workbuddy:token_count',{},6000);assert.equal(s.list(7000)[0].state,'working');
});
test('provider ids do not collide and stale tasks expire',()=>{
 const s=new TaskStore();s.put('grok','x','working','external',{},1000);s.put('workbuddy','x','working','external',{},1000);
 assert.equal(s.list(2000).length,2);assert.equal(s.list(3602000).length,0);assert.equal(s.tasks.size,2);
});
test('a busy application cannot crowd other opened agents out of the task slots',()=>{
 const s=new TaskStore();for(let i=0;i<10;i++)s.put('codex','x'+i,'working','task_started',{},2000+i);
 s.put('muse','m','working','external',{},1000);s.put('claude','c','waiting_user','external',{},1001);
 const list=s.list(3000);assert.equal(list.length,12);assert.ok(list.some(t=>t.agent==='Muse'));assert.ok(list.some(t=>t.agent==='Claude'));
});
