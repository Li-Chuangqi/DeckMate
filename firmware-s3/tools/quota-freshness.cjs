'use strict';
// Cache timestamps describe a service reading, never the time we copied a file.
function currentQuota(value,now=Date.now(),maxAgeSeconds=300){
  if(!value)return null;
  const epoch=now/1000,age=epoch-value.observedAt;
  const fresh=Number.isFinite(age)&&age>=-60&&age<=maxAgeSeconds;
  const windows=(value.windows||[]).map(w=>fresh&&w&&Number.isFinite(w.remaining)&&
    w.remaining>=0&&w.remaining<=100&&(!w.resetAt||w.resetAt>epoch)?w:null);
  return {...value,windows,manualResets:fresh?value.manualResets:null,
    stale:!fresh||windows.every(w=>!w),source:fresh?value.source:value.source+' / 待刷新'};
}
module.exports={currentQuota};
