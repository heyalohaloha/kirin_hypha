// Static CI inventory and bounded failure summary. Never executes workflow run commands.
import fs from 'node:fs';
import path from 'node:path';
import {pathToFileURL,fileURLToPath} from 'node:url';
const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const ext='(?:mjs|js|sh|ps1|py|json)';
export function sourceReferences(text){
 const out=new Set();
 // Only explicit repository-relative tool paths; dynamic/runner outputs are not source fixtures.
 for(const match of text.matchAll(new RegExp('(?:^|[\\s"\x27])((?:scripts|tools)/[A-Za-z0-9_./-]+\\.'+ext+')(?=[\\s"\x27]|$)','gm')))out.add(match[1]);
 return [...out].sort();
}
export function inventory(workflows){
 const jobs=[];
 for(const [file,text] of Object.entries(workflows)){
  let current;
  const section=text.split(/^jobs:\s*$/m)[1]??'';
  for(const line of section.split(/\r?\n/)){
   const next=line.match(/^  ([A-Za-z0-9_-]+):\s*$/);
   if(next){current={file,id:next[1],runner:null,timeout:null,needs:[],steps:[]};jobs.push(current);continue;}
   if(!current)continue;
   const runner=line.match(/^    runs-on:\s*(.+)$/);if(runner)current.runner=runner[1];
   const time=line.match(/^    timeout-minutes:\s*(.+)$/);if(time)current.timeout=time[1];
   const needs=line.match(/^    needs:\s*\[([^\]]+)\]/);if(needs)current.needs=needs[1].split(',').map(x=>x.trim());
   const step=line.match(/^      - name:\s*(.+)$/);if(step)current.steps.push(step[1]);
  }
 }
 return jobs;
}
export function summarizeCTest(text){
 const unique=new Set();
 for(const line of text.split(/\r?\n/)){
  // CTest's LastTestsFailed.log has ordinal:name. Do not publish paths, user output, or arbitrary text.
  const m=line.match(/^\s*(\d+):((?:kirin|hypha)_[A-Za-z0-9_-]{1,160})\s*$/);
  if(m)unique.add(m[2]);
 }
 return unique.size?['### Native tests reported failed','CTest failure names only; inspect the failing step for exact reason.',...Array.from(unique).sort().map(n=>'- `'+n+'`')].join('\n')+'\n':'### Native failure summary\nNo recognized failure names in the latest CTest failure index. This is not a pass result.\n';
}
export function summarizeJUnit(xmlTexts){
 const failed=new Map();
 for(const xml of xmlTexts){
  for(const testcase of xml.matchAll(/<testcase\b([^>]*?)(?:\/>|>([\s\S]*?)<\/testcase>)/g)){
   const name=testcase[1].match(/\bname="((?:kirin|hypha)_[A-Za-z0-9_-]{1,160})"/)?.[1];
   if(!name)continue;
   const body=testcase[2]??'';
   const reason=/<failure\b/.test(body)?'failed':/<error\b/.test(body)?'error':/<skipped\b/.test(body)?'not run':null;
   if(reason)failed.set(name,reason);
  }
 }
 return [...failed].sort(([a],[b])=>a.localeCompare(b));
}
export function missingSourceReferences(repo, files){
 return Object.entries(files).flatMap(([file,text])=>sourceReferences(text).filter(ref=>!fs.existsSync(path.join(repo,ref))).map(ref=>({file,ref})));
}
if(process.argv[1]&&import.meta.url===pathToFileURL(fs.realpathSync(process.argv[1])).href){
 const args=process.argv.slice(2);
 if(args[0]==='--ctest-summary'){
  const dir=args[1],output=args[2];
  if(!dir||!output){console.log('Native failure summary unavailable (no build or summary path); not a pass result.');}
  else{
   const f=path.join(dir,'Testing','Temporary','LastTestsFailed.log');
   const raw=fs.existsSync(f)&&fs.statSync(f).size<=1024*1024?fs.readFileSync(f,'utf8'):'';
   const reports=fs.existsSync(dir)&&fs.statSync(dir).isDirectory()
     ?fs.readdirSync(dir).filter(n=>/^ci-[a-z0-9-]+\.xml$/.test(n)).slice(0,80).map(n=>path.join(dir,n)).filter(p=>fs.statSync(p).isFile()&&fs.statSync(p).size<=8*1024*1024).map(p=>fs.readFileSync(p,'utf8')):[];
   const failed=summarizeJUnit(reports);
   fs.appendFileSync(output,failed.length?['### Native contract failures (all written reports)',...failed.map(([name,reason])=>'- '+name+': '+reason),'Raw output and exact cause remain in the failed CI step; do not infer release pass from this list.'].join('\n')+'\n':summarizeCTest(raw));
  }
 }else if(args[0]==='--inventory'){
  const files=Object.fromEntries(['.github/workflows/ci.yml','.github/workflows/aax-phase-a.yml','scripts/test_release_source.sh','scripts/test_lightweight_contract.sh'].map(f=>[f,fs.readFileSync(path.join(root,f),'utf8')]));
  console.log(JSON.stringify({jobs:inventory(Object.fromEntries(Object.entries(files).filter(([file])=>file.endsWith('.yml')))),missing:missingSourceReferences(root,files),sourceRefs:Object.fromEntries(Object.entries(files).map(([file,txt])=>[file,sourceReferences(txt).length]))},null,2));
 }else throw Error('use --inventory or --ctest-summary');
}
