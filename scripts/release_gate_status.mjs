import fs from 'node:fs';
import {fileFact} from './ls_release/hypha_release_contract.mjs';
import {pathToFileURL} from 'node:url';
import {STAGES} from './ls_release/release_stages.mjs';
export function status(state, commit) {
 if(!/^[0-9a-f]{40}$/.test(commit))throw Error('Require exact commit');
 return STAGES.map(stage=>{
  if(stage==='ls' && !state?.inputs?.lsState)return {stage,status:'NOT_IN_SCOPE',reason:'Lemon Squeezy: owner instruction, not used'};
  const row=state?.stages?.[stage];
  if(!state)return {stage,status:'MISSING',reason:'No state file'};
  if(!row)return {stage,status:'MISSING',reason:'No stage record'};
  if(state.candidate?.commit!==commit)return {stage,status:'WRONG_COMMIT',reason:'Different candidate'};
  if(row.status!=='PASS')return {stage,status:'UNVERIFIED',reason:'Stage not PASS'};
  if(!Array.isArray(row.facts)||!row.facts.length)return {stage,status:'MISSING',reason:'No retained facts'};
  for(const f of row.facts){
   try{
    if(typeof f.path!=='string'||!f.path||typeof f.sha256!=='string'||!(/^[a-f0-9]{64}$/).test(f.sha256))throw Error('missing or invalid file fact');
    const actual=fileFact(f.path); // nonempty stable regular local file; not an approval
    if(actual.sha256!==f.sha256||(f.bytes!==undefined&&f.bytes!==actual.bytes))return {stage,status:'HASH_MISMATCH',reason:'Retained file SHA differs'};
   }catch{return {stage,status:'UNVERIFIED',reason:'Missing, changed or non-file fact; use existing gate verifier'};}
  }
  return {stage,status:'RETAINED_FILE_MATCH',reason:'Same commit, recorded PASS and file hashes; not a new approval'};
 });
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
 const args=process.argv.slice(2);let commit,stateFile;
 while(args.length){const a=args.shift();if(a==='--commit')commit=args.shift();else if(a==='--state')stateFile=args.shift();else throw Error('Unknown argument');}
 let state=null;
 if(stateFile){try{state=JSON.parse(fs.readFileSync(stateFile,'utf8'));}catch(error){if(error.code!=='ENOENT')throw error;}}
 for(const row of status(state,commit))console.log([row.stage,row.status,row.reason].join('\t'));
}
