#!/usr/bin/env node
'use strict';
const fs=require('node:fs'),path=require('node:path'),os=require('node:os');
const {MAP}=require('./agent-hook.cjs');
const quote=s=>"'"+s.replaceAll("'","'\\''")+"'";
const MARKER='agent-deck-observer-v1';
function install(agent,home=os.homedir()){
 const roots={gemini:'.gemini',cursor:'.cursor',copilot:'.copilot'};
 if(!roots[agent])throw Error('unsupported_hook');
 const root=path.join(home,roots[agent]);if(!fs.existsSync(root))return {agent,updated:false,reason:'not_installed'};
 const file=path.join(root,agent==='gemini'?'settings.json':agent==='cursor'?'hooks.json':'hooks/agent-deck.json');
 let original=null;try{const s=fs.lstatSync(file);if(!s.isFile()||s.isSymbolicLink()||s.size>1024*1024)throw Error('unsafe_settings');original=fs.readFileSync(file,'utf8');}catch(e){if(e.code!=='ENOENT')throw e;}
 const config=original===null?{}:JSON.parse(original.replace(/^\uFEFF/,''));
 if(!config||typeof config!=='object'||Array.isArray(config))throw Error('invalid_settings');
 if(config.disableAllHooks===true||config.hooksConfig?.enabled===false)return {agent,updated:false,reason:'disabled'};
 if(config.hooks!=null&&(typeof config.hooks!=='object'||Array.isArray(config.hooks)))throw Error('invalid_hooks');
 config.hooks||={};if(agent!=='gemini'){if(config.version!=null&&config.version!==1)throw Error('unsupported_version');config.version=1;}
 let changed=false;
 for(const event of Object.keys(MAP[agent])){
  const entries=config.hooks[event]??=[];if(!Array.isArray(entries))throw Error('invalid_event_hooks');config.hooks[event]=entries;
  const command=[process.execPath,path.join(__dirname,'agent-hook.cjs'),agent,event,MARKER].map(quote).join(' ');
  const hook=agent==='copilot'?{type:'command',bash:command,timeoutSec:1}:agent==='gemini'?{type:'command',name:MARKER,command,timeout:1000}:{command,timeout:1};
  const own=entries.find(e=>agent==='gemini'?e.hooks?.some(h=>h.name===MARKER):String(e.command||e.bash||'').includes(MARKER));
  if(own){
   const previous=agent==='gemini'?own.hooks.find(h=>h.name===MARKER):own;
   if(JSON.stringify(previous)!==JSON.stringify(hook)){Object.assign(previous,hook);changed=true;}
  }else{entries.push(agent==='gemini'?{matcher:'',hooks:[hook]}:hook);changed=true;}
 }
 if(!changed)return {agent,updated:false,reason:'already_installed'};
 fs.mkdirSync(path.dirname(file),{recursive:true,mode:0o700});
 if(original!==null){try{fs.writeFileSync(file+'.agent-deck-backup',original,{flag:'wx',mode:0o600});}catch(e){if(e.code!=='EEXIST')throw e;}}
 let current=null;try{current=fs.readFileSync(file,'utf8');}catch(e){if(e.code!=='ENOENT')throw e;}
 if(current!==original)throw Error('settings_changed');
 const temp=file+'.agent-deck-'+process.pid+'.tmp';
 try{fs.writeFileSync(temp,JSON.stringify(config,null,2)+'\n',{flag:'wx',mode:0o600});fs.renameSync(temp,file);}finally{try{fs.unlinkSync(temp);}catch{}}
 return {agent,updated:true,events:Object.keys(MAP[agent]).length};
}
module.exports={install};if(require.main===module)for(const agent of Object.keys(MAP)){try{console.log(JSON.stringify(install(agent)));}catch(e){console.log(JSON.stringify({agent,error:e.message}));process.exitCode=1;}}
