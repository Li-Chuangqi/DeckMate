#!/usr/bin/env node
// Deterministic native mask pipeline. No generated logo approximations.
'use strict';
const fs=require('node:fs'),path=require('node:path');
let sharp;try{sharp=require('sharp');}catch{sharp=require(path.join(process.env.HOME,'.cache/codex-runtimes/codex-primary-runtime/dependencies/node/node_modules/sharp'));}
const {CATALOG}=require('./agent-catalog.cjs');
const root=path.join(__dirname,'..'),src=path.join(__dirname,'agents/icons-src'),out=path.join(__dirname,'agents/masks');fs.mkdirSync(out,{recursive:true});
const sources=JSON.parse(fs.readFileSync(path.join(src,'sources.json')));
(async()=>{
 for(let index=0;index<CATALOG.length;index++){
  const a=CATALOG[index];let alpha;
  if(index<6&&!a.iconSource){alpha=fs.readFileSync(path.join(root,'assets/agent-inverse',a.icon+'.a8'));}
  else{
   const source=sources.find(s=>s.id===a.id);if(!source?.file)throw Error('missing source '+a.id);
   let input=fs.readFileSync(path.join(src,source.file));
   // Continue's official source is a wordmark: crop its original symbol at left.
   if(a.id==='continue')input=Buffer.from(input.toString().replace(/viewBox="[^"]*"/,'viewBox="20 20 65 65"'));
   const {data,info}=await sharp(input,{density:600}).resize(216,216,{fit:'contain',background:'#00000000'}).ensureAlpha().raw().toBuffer({resolveWithObject:true});
   // SVGs are monochrome alpha masks. Vendor favicons may carry an opaque tile.
   const opaque=data.filter((_,i)=>i%4===3).every(v=>v===255);
   const bg=[data[0],data[1],data[2]];const mask=Buffer.alloc(info.width*info.height);
   for(let i=0;i<mask.length;i++){
    const r=data[i*4],g=data[i*4+1],b=data[i*4+2],t=data[i*4+3];
    mask[i]=opaque?Math.min(255,Math.round(Math.max(Math.abs(r-bg[0]),Math.abs(g-bg[1]),Math.abs(b-bg[2]))*1.3)):t;
   }
   let left=info.width,top=info.height,right=-1,bottom=-1;
   for(let y=0;y<info.height;y++)for(let x=0;x<info.width;x++)if(mask[y*info.width+x]>32){left=Math.min(left,x);top=Math.min(top,y);right=Math.max(right,x);bottom=Math.max(bottom,y);}
   if(right<left)throw Error('empty glyph '+a.id);
   const fitted=await sharp(mask,{raw:{width:info.width,height:info.height,channels:1}}).extract({left,top,width:right-left+1,height:bottom-top+1}).resize(34,34,{fit:'contain',background:'#000000',kernel:'lanczos3'}).toColourspace('b-w').raw().toBuffer();
   alpha=Buffer.alloc(1296);for(let y=0;y<34;y++)fitted.copy(alpha,(y+1)*36+1,y*34,(y+1)*34);
  }
  if(alpha.length!==1296)throw Error('mask size '+a.id);
  const a4=Buffer.alloc(648);for(let i=0;i<648;i++)a4[i]=(Math.round(alpha[i*2]/17)<<4)|Math.round(alpha[i*2+1]/17);
  fs.writeFileSync(path.join(out,a.id+'.a4'),a4);
  const rgba=Buffer.alloc(48*48*4);for(let i=0;i<48*48;i++){rgba.set([243,245,247,255],i*4);}
  for(let y=0;y<36;y++)for(let x=0;x<36;x++){
   const aa=((a4[Math.floor((y*36+x)/2)]>>(x%2===0?4:0))&15)*17;
   for(let c=0;c<3;c++)rgba[((y+6)*48+x+6)*4+c]=Math.round(rgba[((y+6)*48+x+6)*4+c]*(1-aa/255));
  }
  // Radius10 is native LVGL on hardware; previews mirror it.
  const rounded=Buffer.from('<svg width="48" height="48"><rect width="48" height="48" rx="10" fill="white"/></svg>');
  await sharp(rgba,{raw:{width:48,height:48,channels:4}}).composite([{input:rounded,blend:'dest-in'}]).png().toFile(path.join(out,a.id+'.png'));
 }
 console.log('40 brand glyphs fitted; A4 masks = 25920 bytes');
})().catch(e=>{console.error(e.message);process.exitCode=1;});
