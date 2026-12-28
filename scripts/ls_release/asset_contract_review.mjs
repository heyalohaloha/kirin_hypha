// Read-only comparison of two exact local Git commits. No registry writer or release action.
// A positive result is a recommendation to the maintainer, not distribution authorization.
import {execFileSync} from 'node:child_process';
import {createHash} from 'node:crypto';
import {fileURLToPath} from 'node:url';
import path from 'node:path';
const CMAKE='juce_shell/CMakeLists.txt';
const REGISTRY='docs/provenance/asset_distribution_registry.json';
const hash=bytes=>createHash('sha256').update(bytes).digest('hex');
const commitId = x => typeof x==='string' && /^[a-f0-9]{40}(?:[a-f0-9]{24})?$/.test(x);
const safeRelative = p=>typeof p==='string' && /^[A-Za-z0-9_./-]+$/.test(p) && !p.startsWith('/') && !p.split('/').some(x=>!x || x==='.' || x==='..');
const assetToken=/\$\{CMAKE_CURRENT_SOURCE_DIR\}\/\.\.\/([^\s)]+)/g;
const relevant=/KIRIN_HYPHA_DATA_SOURCES|KIRIN_HYPHA_KIMERA|KirinHyphaData|juce_add_binary_data|\b(?:include|add_subdirectory)\s*\(|\.(?:png|jpe?g|gif|svg|otf|ttf|woff2?)(?:\b|$)/i;
function parseRegistry(raw){
 const reg=JSON.parse(raw);
 if(reg.schema!=='hypha-asset-distribution-registry-v1'||!Array.isArray(reg.assets)) throw Error('invalid registry');
 const map=new Map();
 for(const a of reg.assets){
  if(!safeRelative(a.path)||map.has(a.path)||!/^[a-f0-9]{64}$/.test(a.sha256)||!['verified','hold'].includes(a.status))throw Error('invalid/duplicate asset record');
  map.set(a.path,a);
 }
 return {reg,map};
}
function declarations(cmake){
 const init=[...cmake.matchAll(/set\(KIRIN_HYPHA_DATA_SOURCES\s+([\s\S]*?)\)/g)];
 if(init.length!==1)throw Error('unrecognized DATA_SOURCES declaration');
 const paths=[...init[0][1].matchAll(assetToken)].map(m=>m[1]);
 if(!paths.length||init[0][1].replace(assetToken,'').trim()||paths.some(p=>!safeRelative(p))||new Set(paths).size!==paths.length)throw Error('unrecognized DATA_SOURCES items');
 const start=init[0].index;
 const end=cmake.indexOf('set(KIRIN_HYPHA_WIDGETS_SOURCE',start);
 if(end<0)throw Error('embedding contract boundary unavailable');
 const block=cmake.slice(start,end);
 const remaining=cmake.slice(0,start)+cmake.slice(end);
 const extra=remaining.split(/\r?\n/).filter(l=>relevant.test(l));
 return {paths,block,extra};
}
function same(a,b){return JSON.stringify(a)===JSON.stringify(b);}
function summarize(patch){
 const counts={add_test:{added:0,removed:0},add_executable:{added:0,removed:0},target_link:{added:0,removed:0},other:{added:0,removed:0}};
 let embed=false; const embeddingLines={added:0,removed:0};
 for(const line of patch.split(/\r?\n/)){
  if(!/^[+-]/.test(line)||/^\+\+\+|^---/.test(line))continue;
  const t=line.slice(1), key=/\badd_test\s*\(/i.test(t)?'add_test':/\badd_executable\s*\(/i.test(t)?'add_executable':/\btarget_link_libraries\s*\(/i.test(t)?'target_link':'other';
  const side=line[0]==='+'?'added':'removed';
  if(relevant.test(t)){embed=true;embeddingLines[side]++;}
  else counts[key][side]++;
 }
 return {counts,embed,embeddingLines};
}
function assetRows(read,commit,paths,map){
 return paths.map(p=>{
  let actual=null;
  try{actual=hash(read(commit,p));}catch{/* missing asset is a visible hold row, not approval */}
  const reg=map.get(p);
  return {name:path.posix.basename(p),path:p,sha256:actual,registeredSha256:reg?.sha256??null,status:reg?.status??'missing',
   allowedUses:[...(reg?.allowedUses??[])].sort(),rightsEvidence:reg?.rightsEvidence??null,
   verified:reg?.status==='verified'&&reg.sha256===actual&&Array.isArray(reg.allowedUses)&&reg.allowedUses.includes('binary')&&typeof reg.rightsEvidence==='string'&&Boolean(reg.rightsEvidence.trim())};
 });
}
export function review({previous,candidate,read,patch,modules}){
 if(!commitId(previous)||!commitId(candidate))throw Error('exact local commit IDs required');
 const a=read(previous,CMAKE),b=read(candidate,CMAKE);
 const ra=parseRegistry(read(previous,REGISTRY).toString('utf8')),rb=parseRegistry(read(candidate,REGISTRY).toString('utf8'));
 const old=declarations(a.toString('utf8')),next=declarations(b.toString('utf8'));
 const prior=assetRows(read,previous,old.paths,ra.map),future=assetRows(read,candidate,next.paths,rb.map);
 const x=new Map(prior.map(r=>[r.path,r])),y=new Map(future.map(r=>[r.path,r]));
 const removed=prior.filter(r=>!y.has(r.path)),added=future.filter(r=>!x.has(r.path)),changed=future.filter(r=>x.has(r.path)&&!same(x.get(r.path),r)).map(r=>({before:x.get(r.path),after:r}));
 const top=summarize(patch(previous,candidate,CMAKE));
 const included=modules(previous,candidate).map(p=>({path:p,...summarize(patch(previous,candidate,p))}));
 const declarationChanged=old.block!==next.block||!same(old.extra,next.extra);
 const rightsChanged=added.length+removed.length+changed.length>0||declarationChanged||top.embed||included.some(r=>r.embed);
 const reviewedBase=ra.reg.embedContractSha256===hash(a)&&rb.reg.embedContractSha256===ra.reg.embedContractSha256;
 const sameFour=prior.length===4&&future.length===4&&future.every(r=>r.verified)&&prior.every(r=>r.verified);
 const approved=!rightsChanged&&reviewedBase&&sameFour;
 const result={previous,candidate,embedded:{added,removed,changed,declarationChanged,rows:future},nonEmbeddingCmake:top.counts,embeddingRelatedLines:top.embeddingLines,includedCmake:included.map(({path,counts,embed,embeddingLines})=>({path,counts,embeddingRelatedChange:embed,embeddingLines})),reviewedBase,sameFour,
  decision:approved?'hash を替えてよい（主管の最終候補レビュー用）':'許諾の確認が要る',distributionApproved:false};
 // Do not leak a prospective contract hash through a rejected output; existing asset hashes
 // are input evidence only. The registry is never changed by this tool.
 if(approved)result.newEmbedContractSha256=hash(b);
 return result;
}
function gitAdapter(repo){
 const git=(args)=>execFileSync('git',['-C',repo,...args],{encoding:null,maxBuffer:32*1024*1024,stdio:['ignore','pipe','pipe'],env:{...process.env,GIT_NO_LAZY_FETCH:'1',GIT_TERMINAL_PROMPT:'0',GIT_OPTIONAL_LOCKS:'0'}});
 const checked=new Set();
 function check(commit){
  if(!commitId(commit))throw Error('exact local commit IDs required');
  if(!checked.has(commit)){
   if(git(['cat-file','-t',commit]).toString('utf8').trim()!=='commit')throw Error('commit unavailable');
   checked.add(commit);
  }
 }
 return {
  read(commit,file){check(commit);if(!safeRelative(file))throw Error('invalid source path');return git(['show',commit+':'+file]);},
  patch(old,next,file){check(old);check(next);if(!safeRelative(file))throw Error('invalid source path');return git(['diff','--no-ext-diff','--no-textconv','--no-renames','--unified=0',old,next,'--',file]).toString('utf8');},
  modules(old,next){check(old);check(next);return git(['diff','--no-renames','--name-only','-z',old,next,'--','juce_shell']).toString('utf8').split('\0').filter(p=>p&&p!==CMAKE&&(p.endsWith('.cmake')||p.endsWith('/CMakeLists.txt'))&&safeRelative(p));},
 };
}
if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)){
 try{
  const [previous,candidate,...rest]=process.argv.slice(2);
  if(rest.length&&!(rest.length===2&&rest[0]==='--repo'))throw Error('usage: previous candidate [--repo local-checkout]');
  const repo=rest.length?rest[1]:path.resolve(path.dirname(fileURLToPath(import.meta.url)),'../..');
  const result=review({previous,candidate,...gitAdapter(repo)});
  console.log(JSON.stringify(result,null,2));
  if(!Object.hasOwn(result,'newEmbedContractSha256'))process.exitCode=1;
 }catch(e){console.error('許諾の確認が要る: '+(e.code==='ENOENT'?'local commit unavailable': 'source comparison unavailable or unrecognized'));process.exitCode=1;}
}
