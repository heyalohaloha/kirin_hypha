// A local evidence inventory only; never sets release, host or other acceptance status.
import {createHash} from 'node:crypto';
import {openSync, readSync, closeSync, fstatSync, realpathSync, readFileSync, constants} from 'node:fs';
import {resolve, relative, isAbsolute, sep} from 'node:path';
import {fileURLToPath} from 'node:url';
export const rowIds=Object.freeze(["provenance-inputs", "ci", "source-delivery", "macos-au-vst3", "macos-aax", "windows", "freeze", "packages", "hosts", "provenance", "distribution", "github", "hp", "postrelease", "ls", "macOS/x86_64/AU", "macOS/x86_64/VST3", "macOS/x86_64/AAX", "Windows/x64/VST3", "Windows/x64/AAX", "normal-bit-identical", "LISTEN-clock-PDC", "Live-Blind-anonymity", "pair/combinations", "high-rate-192k", "A4-to-A5-payload-continuity", "macOS-clean-install", "Windows-clean-install", "all-signatures", "rollback-preparation", "user-download-install", "macOS-public-pass", "Windows-public-pass", "HOST_U07", "VU_RECEIVE", "WINDOWS_CI", "EXTERNAL_REVIEW", "OS_EXTERNAL_REVIEW", "PATH2", "DISTRIBUTION"]);
const shaPattern=/^[a-f0-9]{64}$/;
const commitPattern=/^[a-f0-9]{40}$/;
const stampPattern=/^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}(?:\.\d+)?(?:Z|[+-]\d{2}:\d{2})$/;
const within=(root,p)=>{const r=relative(root,p);return r!==''&&!isAbsolute(r)&&r!=='..'&&!r.startsWith('..'+sep);};
export function readArtifact(root, rel) {
 if(typeof rel!=='string'||!rel||isAbsolute(rel)||rel.includes('\\')||rel.split('/').some(p=>!p||p==='.'||p==='..'))return {state:'invalid_path'};
 let fd;
 try {
  const path=resolve(root,rel), real=realpathSync(path);
  if(!within(root,path)||real!==path)return {state:'invalid_path'};
  fd=openSync(path,constants.O_RDONLY|constants.O_NOFOLLOW);
  const a=fstatSync(fd);
  if(!a.isFile()||a.size>64*1024*1024)return {state:'not_bounded_regular_file'};
  const h=createHash('sha256'); const b=Buffer.alloc(65536);let bytes=0,n;
  while((n=readSync(fd,b,0,b.length,null))>0){bytes+=n;if(bytes>64*1024*1024)return {state:'not_bounded_regular_file'};h.update(b.subarray(0,n));}
  const z=fstatSync(fd);if(a.size!==bytes||z.size!==bytes||z.mtimeMs!==a.mtimeMs||z.ctimeMs!==a.ctimeMs)return {state:'unstable_file'};
  return {state:'read',sha256:h.digest('hex'),bytes};
 }catch(e){return {state:e.code==='ENOENT'?'missing_file':'unreadable_file'};}finally{if(fd!==undefined)closeSync(fd);}
}
export function inspectIndex(doc, allowedRoot, candidateCommit) {
 if(!commitPattern.test(candidateCommit))throw Error('full candidate commit required');
 if(!doc||!Array.isArray(doc.rows)||doc.rows.length!==rowIds.length)throw Error('exact 40 rows required');
 const root=realpathSync(allowedRoot);const seen=new Set();
 for(const r of doc.rows){if(!r||!rowIds.includes(r.id)||seen.has(r.id)||!Array.isArray(r.evidence))throw Error('unknown or duplicate row');seen.add(r.id);}
 return rowIds.map(id=>{
 const row=doc.rows.find(r=>r.id===id);
 const items=row.evidence.map(e=>{
  if(!e||typeof e!=='object'||!shaPattern.test(e.sha256))return {state:'invalid_evidence'};
  const result=readArtifact(root,e.path);
  if(result.state!=='read')return {...result,path:e.path};
  if(result.sha256!==e.sha256)return {...result,path:e.path,state:'sha_mismatch'};
  if(!commitPattern.test(e.sourceCommit??''))return {...result,path:e.path,state:'unknown_source_commit'};
  if(e.sourceCommit!==candidateCommit)return {...result,path:e.path,state:'candidate_mismatch_retake'};
  if(!stampPattern.test(e.observedAt??'')||!Number.isFinite(Date.parse(e.observedAt))) return {...result,path:e.path,state:'missing_observation_time'};
  return {...result,path:e.path,state:'same_candidate_bytes_only'};
 });
 return {id,items,state:items.length?'inventory_only':'no_evidence',releaseGrade:'not_assessed'};
 });
}
if(process.argv[1]&&realpathSync(resolve(process.argv[1]))===fileURLToPath(import.meta.url)){
 try{
  if(process.argv.length!==5)throw Error('usage: node release_evidence_local_index.mjs <authorized QA root> <index JSON> <full candidate commit>');
  const results=inspectIndex(JSON.parse(readFileSync(process.argv[3],'utf8')),process.argv[2],process.argv[4]);
  const field=x=>String(x??'').replace(/[\t\r\n]/g,' ');
  console.log('row\tpath\tstate\tbytes\tsha256\trelease_grade');
  for(const r of results)for(const x of r.items.length?r.items:[{state:'no_evidence'}])console.log([r.id,x.path,x.state,x.bytes,x.sha256,r.releaseGrade].map(field).join('\t'));
 }catch(e){console.error(e.message);process.exitCode=2;}
}
