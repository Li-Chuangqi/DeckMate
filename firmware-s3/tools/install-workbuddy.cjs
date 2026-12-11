#!/usr/bin/env node
'use strict';
const fs=require('node:fs'),path=require('node:path'),os=require('node:os');
const EVENTS=['SessionStart','SessionEnd','UserPromptSubmit','PreToolUse','PostToolUse','PostToolUseFailure','PermissionRequest','Notification','Stop','StopFailure','PreCompact'];
function install(root=path.join(os.homedir(),'.workbuddy')){
 const file=path.join(root,'settings.json'),marker='agent-deck-workbuddy-hook';
 const original=fs.readFileSync(file,'utf8'),config=JSON.parse(original.replace(/^\uFEFF/,''));
 if(!config||typeof config!=='object'||Array.isArray(config))throw Error('invalid_settings');
 if(config.disableAllHooks===true)return {updated:false,disabled:true};
 if(config.hooks!=null&&(typeof config.hooks!=='object'||Array.isArray(config.hooks)))throw Error('invalid_hooks');
 config.hooks||={};const quote=s=>"'"+s.replaceAll("'","'\\''")+"'";
 const command=quote(process.execPath)+' '+quote(path.join(__dirname,'workbuddy-hook.cjs'))+' '+marker;
 let changed=false;
 for(const event of EVENTS){
  const entries=config.hooks[event]??=[];if(!Array.isArray(entries))throw Error('invalid_event_hooks');
  config.hooks[event]=entries;
  const own=entries.flatMap(e=>Array.isArray(e?.hooks)?e.hooks:[]).find(h=>h.type==='command'&&typeof h.command==='string'&&h.command.includes(marker));
  if(own){if(own.command!==command||own.timeout!==2){own.command=command;own.timeout=2;changed=true;}}
  else{entries.push({matcher:'',hooks:[{type:'command',command,timeout:2}]});changed=true;}
 }
 if(!changed)return {updated:false};
 try{fs.writeFileSync(file+'.agent-deck-backup',original,{flag:'wx',mode:0o600});}catch(e){if(e.code!=='EEXIST')throw e;}
 // Refuse to clobber a concurrent edit of the user's application settings.
 if(fs.readFileSync(file,'utf8')!==original)throw Error('settings_changed');
 const tmp=file+'.agent-deck-'+process.pid+'.tmp';
 try{fs.writeFileSync(tmp,JSON.stringify(config,null,2)+'\n',{flag:'wx',mode:0o600});fs.renameSync(tmp,file);}finally{try{fs.unlinkSync(tmp);}catch{}}
 return {updated:true,events:EVENTS.length};
}
module.exports={install,EVENTS};if(require.main===module)console.log(JSON.stringify(install()));
