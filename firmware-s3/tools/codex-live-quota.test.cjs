'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const {EventEmitter}=require('node:events');
const {PassThrough,Writable}=require('node:stream');
const {quotaFromResponse,queryQuota,LiveQuotaReader}=require('./codex-live-quota.cjs');
const {currentQuota}=require('./quota-freshness.cjs');
const rate={limitId:'codex',primary:{usedPercent:37,windowDurationMins:300,resetsAt:1900000300},secondary:{usedPercent:18,windowDurationMins:10080,resetsAt:1900086400}};
test('official codex bucket, durations and available reset credits are preserved',()=>{
 const q=quotaFromResponse({rateLimits:{...rate,primary:{usedPercent:99}},rateLimitsByLimitId:{codex:rate},rateLimitResetCredits:{availableCount:1}},1900000000000);
 assert.equal(q.windows[0].remaining,63);assert.equal(q.windows[1].remaining,82);assert.equal(q.manualResets,1);assert.equal(q.windows[0].windowDurationMins,300);
 assert.equal(quotaFromResponse({rateLimits:rate,rateLimitsByLimitId:{other:rate}}),null);
 assert.equal(quotaFromResponse({rateLimits:{...rate,primary:null,secondary:null}}).windows[0],null);
});
test('expired windows never become 100%; old and future readings never look current',()=>{
 const q=quotaFromResponse({rateLimits:rate},1900000000000);
 assert.equal(currentQuota(q,1900000299000).windows[0].remaining,63);
 const reset=currentQuota(q,1900000300000);assert.equal(reset.windows[0],null);assert.equal(reset.windows[1].remaining,82);
 assert.ok(currentQuota(q,1900000301000).windows.every(w=>w===null));
 assert.ok(currentQuota(q,1899999900000).windows.every(w=>w===null));
});
function fakeServer({responseAccount='a',rpcError=false}={}){
 const calls=[];const child=new EventEmitter();child.stdout=new PassThrough();child.kill=()=>{child.killed=true;};
 child.stdin=new Writable({write(chunk,encoding,done){
  const request=JSON.parse(chunk);calls.push(request);
  const result=request.id===1?{}:{accountId:responseAccount,rateLimits:rate};
  if(request.id)queueMicrotask(()=>child.stdout.write(JSON.stringify(rpcError&&request.id===2?{id:2,error:{code:-32600}}:{id:request.id,result})+'\n'));
  done();
 }});return {child,calls,spawnProcess:()=>child};
}
test('read-only RPC handshake succeeds without login, reset, or task calls',async()=>{
 const server=fakeServer();const q=await queryQuota('fake',{spawnProcess:server.spawnProcess});
 assert.equal(q.windows[0].remaining,63);assert.ok(server.child.killed);
 assert.deepEqual(server.calls.map(c=>c.method),['initialize','initialized','account/rateLimits/read']);
 assert.equal(server.calls[0].params.capabilities.explicitGatewayOauth,true);
});
test('missing account identity, service failure and cancellation reject safely',async()=>{
 for(const options of [{responseAccount:null},{rpcError:true}]){
  const server=fakeServer(options);await assert.rejects(queryQuota('fake',{spawnProcess:server.spawnProcess}),/quota_/);assert.ok(server.child.killed);
 }
 const server=fakeServer(),abort=new AbortController();abort.abort();
 await assert.rejects(queryQuota('fake',{spawnProcess:server.spawnProcess,signal:abort.signal}),/cancelled/);assert.equal(server.calls.length,0);
});
test('automatic polls are limited to once a minute and failure clears another-account risk',async()=>{
 let calls=0;const q=quotaFromResponse({rateLimits:rate});const reader=new LiveQuotaReader(async()=>{calls++;if(calls>1)throw Error('signed_out');return q;});
 reader.read(1000);await reader.pending;assert.equal(reader.read(2000),q);assert.equal(calls,1);
 reader.read(61000);await reader.pending;assert.equal(reader.read(62000),null);assert.equal(calls,2);reader.stop();
 reader.read(120000);assert.equal(calls,2);
});
