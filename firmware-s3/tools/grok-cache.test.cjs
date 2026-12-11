'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const {decodeKey,quota,rowsToTasks}=require('./grok-cache.cjs');
test('decodes application cache keys without accessing secrets',()=>assert.equal(decodeKey('MZXW6'),'foo'));
test('Grok percentage and reset time use the recorded service reading',()=>{
 const q=quota({kind:'present',reading:{readAtMs:1796296025931,usage:{percentUsed:1.23,nextResetMs:1796825307779,hasNonZeroIncludedLimit:true}}});
 assert.equal(q.windows[0].remaining,98);assert.equal(q.windows[0].resetAt,1796825307);assert.equal(q.manualResets,null);
 assert.equal(quota({kind:'absent'}),null);
});
test('roster text never fabricates a running or completed task',()=>{
 const ts=1796296025931;const tasks=rowsToTasks({rows:[{id:'a',name:'测试',lastActivityAt:ts,lastEntry:{sessionPreview:{text:'完成了'}}}]},null,ts);
 assert.equal(tasks[0].state,'unknown');assert.match(tasks[0].content,/状态未提供/);
 assert.equal(rowsToTasks({rows:[{id:'a',lastActivityAt:ts-90000000}]},null,ts).length,0);
});
