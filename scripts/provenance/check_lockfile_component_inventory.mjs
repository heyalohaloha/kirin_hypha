// Exact identity/notice review check. No Cargo, source fetch, rights decision or publication.
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import {fileURLToPath} from 'node:url';
const ROOT=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'../..');
const INVENTORY='docs/provenance/lockfile_component_inventory.tsv';
const owned=new Set(['hypha_gui','hypha_pre','hypha_post','kirin_hypha_ffi','kirin_measure','xtask']);
const sha=bytes=>crypto.createHash('sha256').update(bytes).digest('hex');
export function lockPackages(text){
 const blocks=text.split(/^\[\[package\]\]\s*$/m).slice(1);
 const read=(s,k)=>s.match(new RegExp('^'+k+'\\s*=\\s*"([^"\\n]+)"\\s*$','m'))?.[1]||'';
 const rows=blocks.map(s=>({name:read(s,'name'),version:read(s,'version'),source:read(s,'source')||'local workspace/patch',checksum:read(s,'checksum')}));
 if(!rows.length||rows.some(r=>!r.name||!r.version))throw new Error('Invalid lock package block');
 return rows;
}
// TSV generated from the case review uses CSV-style quoted fields; preserve literal tabs/quotes.
export function readTsv(text){
 const lines=text.trimEnd().split(/\r?\n/);
 const parse=line=>{const fields=[];let out='',quoted=false;
  for(let i=0;i<line.length;i++){
   const c=line[i];
   if(c==='"' && quoted && line[i+1]==='"'){out+='"';i++;}
   else if(c==='"'&&(quoted||out===''))quoted=!quoted;
   else if(c==='\t'&&!quoted){fields.push(out);out='';}
   else out+=c;
  }
  if(quoted)throw new Error('Unclosed TSV quote');fields.push(out);return fields;
 };
 const head=parse(lines.shift()||'');return lines.map(line=>{
  const fields=parse(line);if(fields.length!==head.length)throw new Error('TSV column mismatch');
  return Object.fromEntries(head.map((k,i)=>[k,fields[i]]));
 });
}
const key=r=>r.id+'\t'+r.source;
export function compareLockInventory(lockText,tableText){
 const expected=new Map(),actual=new Map(),errors=[];
 for(const p of lockPackages(lockText)){
  const id=p.name+'@'+p.version,k=key({...p,id});
  if(expected.has(k))errors.push('duplicate lock identity '+id);
  expected.set(k,{...p,id});
 }
 for(const row of readTsv(tableText).filter(r=>r.kind==='cargo')){
  const k=key(row);
  if(actual.has(k))errors.push('duplicate inventory identity '+row.id);
  actual.set(k,row);
 }
 for(const [k,p] of expected){
  const row=actual.get(k);
  if(!row){errors.push('missing inventory identity '+p.id);continue;}
  if(row.version!==p.version||row.lock_checksum!==p.checksum)errors.push('version/checksum mismatch '+p.id);
  const ownedMissing=row.declared_license==='not declared'&&owned.has(p.name)&&p.source==='local workspace/patch'&&row.notice_evidence.includes('project LICENSE');
  if(!ownedMissing&&(!row.declared_license||/(?:^|[^a-z0-9])(?:not declared|unknown|noassertion|pending|unverified|tbd|unresolved|unspecified|unconfirmed|missing|none)(?:$|[^a-z0-9])|未確認|不明|要確認|\?/i.test(row.declared_license)))errors.push('unresolved declaration '+p.id);
 }
 for(const [k,row] of actual)if(!expected.has(k))errors.push('extra or stale inventory identity '+row.id);
 return {errors,lockCount:expected.size,inventoryCount:actual.size};
}
export function audit(root=ROOT){
 const read=rel=>{
  if(typeof rel!=='string'||path.isAbsolute(rel)||rel.includes('\\')||rel.split('/').some(p=>!p||p==='..'||p==='.') )throw new Error('Unsafe inventory path');
  let current=root;
  for(const part of rel.split('/')){current=path.join(current,part);if(fs.lstatSync(current).isSymbolicLink())throw new Error('Inventory path is a symlink');}
  if(!fs.statSync(current).isFile())throw new Error('Inventory evidence is not a regular file');
  return fs.readFileSync(current);
 };
 const lock=read('Cargo.lock'),table=read(INVENTORY);
 const result=compareLockInventory(lock.toString('utf8'),table.toString('utf8'));
 const notice=read('THIRD_PARTY_NOTICES.md').toString('utf8');
 if(!notice.includes(INVENTORY)||!notice.includes(sha(lock)))result.errors.push('notice inventory link/lock SHA mismatch');
 const ids=new Set(lockPackages(lock.toString('utf8')).map(p=>p.name+'@'+p.version));
 const retained=JSON.parse(read('THIRD_PARTY_LICENSES/cargo/provenance.json'));
 for(const row of retained.files||[]){
  if(!ids.has(row.id))result.errors.push('retained notice identity is not locked '+row.id);
  if(sha(read(row.path))!==row.sha256)result.errors.push('retained notice hash mismatch '+row.id);
 }
 for(const row of retained.standardTerms||[]){
  if(!ids.has(row.package))result.errors.push('retained reference identity is not locked '+row.package);
  if(sha(read(row.referenceFile))!==row.sha256)result.errors.push('retained standard-terms reference hash mismatch');
 }
 return result;
}
if(process.argv[1]&&fs.realpathSync(process.argv[1])===fs.realpathSync(fileURLToPath(import.meta.url))){
 try{
  const r=audit();for(const e of r.errors)console.error(e);
  console.log('lock inventory '+r.inventoryCount+'/'+r.lockCount+'; '+(r.errors.length?'review required':'identity and retained notice check PASS; not distribution approval'));
  process.exitCode=r.errors.length?1:0;
 }catch(e){console.error(e.message);process.exitCode=1;}
}
