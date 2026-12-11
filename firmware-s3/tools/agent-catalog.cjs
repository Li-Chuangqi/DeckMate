'use strict';
const CATALOG=require('./agents/catalog.json');
const PROVIDERS=CATALOG.map(a=>a.id);
const NAMES=Object.fromEntries(CATALOG.map(a=>[a.id,a.name]));
const BY_ID=Object.fromEntries(CATALOG.map(a=>[a.id,a]));
module.exports={CATALOG,PROVIDERS,NAMES,BY_ID};
