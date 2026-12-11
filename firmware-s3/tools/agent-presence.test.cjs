'use strict';
const test=require('node:test'),assert=require('node:assert/strict');
const {PROVIDERS}=require('./agent-catalog.cjs');
const {PresenceReader,parsePresence}=require('./agent-presence.cjs');
const flags=value=>Object.fromEntries(PROVIDERS.map(id=>[id,value]));
test('only a complete, typed application snapshot can report closed applications',()=>{
 const closed=flags(false);assert.deepEqual(parsePresence(JSON.stringify({known:true,agents:closed})),closed);
 for(const raw of [{known:false,agents:closed},{known:true,agents:{}},{known:true,agents:{...closed,muse:'false'}}]){
  assert.throws(()=>parsePresence(JSON.stringify(raw)));
 }
});
test('failed and expired probes report unknown rather than closed or stale-open',()=>{
 let reply;const p=new PresenceReader({execute:(_h,_a,_o,cb)=>{reply=cb;return {};}});
 assert.equal(p.read(1000).claude,null);p.refresh(1000);reply(null,JSON.stringify({known:true,agents:flags(true)}));
 assert.equal(p.read(1100).muse,true);assert.equal(p.read(11001).muse,null);
 p.refresh(12000);reply(new Error('probe failed'));assert.equal(p.read(12001).codex,null);
});
test('probing does not overlap, and stopping ignores a late result',()=>{
 let calls=0,killed=false,reply;const p=new PresenceReader({execute:(_h,_a,_o,cb)=>{calls++;reply=cb;return {kill(){killed=true;}};}});
 p.refresh(1000);p.refresh(2000);assert.equal(calls,1);p.stop();reply(null,JSON.stringify({known:true,agents:flags(true)}));
 assert.equal(killed,true);assert.equal(p.read(3000).codex,null);
});
