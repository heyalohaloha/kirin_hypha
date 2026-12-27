import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {mkdtempSync, mkdirSync, writeFileSync, readFileSync, rmSync, realpathSync} from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import {proposal} from './qualification_proposal.mjs';
const hash=x=>createHash('sha256').update(x).digest('hex');
const frozen='b9a7765f00000000000000000000000000000000';
const tuples=[
 ['macOS 24A23','REAPER','AU',1,'REAPER'],['macOS 24A23','REAPER','VST3',2,'REAPER'],
 ['macOS 24A23','Cubase','VST3',2,'Cubase 16'],['macOS 24A23','Studio Pro','AU',1,'Studio One'],
 ['macOS 24A23','Studio Pro','VST3',2,'Studio Pro'],['macOS 24A23','Pro Tools','AAX',3,'Pro Tools Developer'],
 ['macOS 24A23','Ableton Live','VST3',2,'Live'], ['macOS 24A23','Bitwig','VST3',2,'BitwigPluginHost-x64'],
 ['macOS 24A23','Bitwig','VST3',2,'BitwigAudioEngine-arm64'],
 ['Windows 10.0.19045.4','REAPER','VST3',2,'REAPER'],['Windows 10.0.19045.4','Cubase','VST3',2,'Cubase16'],
 ['Windows 10.0.19045.4','Studio Pro','VST3',2,'Studio Pro'],['Windows 10.0.19045.4','Sonar/Cakewalk','VST3',2,'Sonar'],
 ['Windows 10.0.19045.4','Pro Tools','AAX',3,'ProTools'],
];
function fixture(t,[os_build,family,wrapper,no,executable],change=()=>{}) {
 const root=realpathSync(mkdtempSync(path.join(os.tmpdir(),'u07-synthetic-')));
 t.after(()=>rmSync(root,{recursive:true,force:true}));
 const judgment='accept/REAL_1214/U07/mock/SUPERVISOR-JUDGE.json';
 const base=path.dirname(path.join(root,judgment)); mkdirSync(base,{recursive:true});
 const format={os_build,executable,architecture:'x86_64',host_version:'1.2.3',wrapper:no,rate_hz:48000,buffer_frames:512,frames:256,channels:2,precision:32};
 const d={commit:frozen,schema:'kirin-u07-family-approval-v1',decision:'approved',approved_by:'FIXTURE ONLY',
   approved_at:'2026-12-19T12:00:00+09:00',format,wrapper,family,peak_dbfs:-20,trials:[],
   gates:Object.fromEntries(['native-binaries','host-format','initial-quiet','pre-write','post-capture','released-quiet','save-readback','positive-controls','repeatability'].map(x=>[x,'pass']))};
 for(let i=1;i<=7;i++) {
   const folder='fixture-'+i, dir=path.join(base,folder); mkdirSync(dir);
   const evidence={trial:folder,stage:i,run:i,process:101,plan:102,pair_generation:'105',
       commit:frozen,source:'clean source',buffer_source:'operator-confirmed DAW setting',
       kind:i<5?'safety':'repeat',peak_dbfs:[-60,-40,-20,-20][i-1]??-20,
       pressed_ns:i*1000,released_ns:i*1000+5,interrupted:false,
       status:i===7?'series captured, review required':'take captured',pre:format,post:format,tap_a:format,tap_b:format};
   for(const f of ['A.f32','B.f32','M.f32','callbacks.csv']) {
     const data=Buffer.from(f==='callbacks.csv'?'event,tick_ns,render,frames,written\n1,1,0,8,8\n6,2,0,8,8\n':f);
     writeFileSync(path.join(dir,f),data);evidence[f+'_sha256']=hash(data);
   }
   change(d,evidence,i);
   const enc=JSON.stringify(evidence);
   writeFileSync(path.join(dir,'evidence.json'),enc);d.trials.push({folder,evidence_sha256:hash(enc)});
 }
 const enc=JSON.stringify(d);
 writeFileSync(path.join(root,judgment),enc);
 return {root,judgment,judgmentSha:hash(enc),expectedCommit:frozen,base};
}
for(const tuple of tuples) test(tuple.slice(0,3).join(' / '),t=>{
 const p=proposal(fixture(t,tuple));
 assert.equal(p.status,'review-draft-only');
 assert.match(p.rustSource,/exact_scope: Some\(ExactHost/);
 assert.match(p.manualEn,/^-/);assert.match(p.manualJa,/（x86_64）/);
});
test('new source, wrong receipt, fabricated/partial/missing proof and changed artefacts stay rejected',t=>{
 const first=fixture(t,tuples[0]);
 assert.throws(()=>proposal({...first,expectedCommit:'a'.repeat(40)}),/matching/);
 assert.throws(()=>proposal({...first,judgmentSha:'a'.repeat(64)}),/digest/);
 for(const bad of [
 (d,e,i)=>{ if(i===5) e.interrupted=true; },
 (d,e,i)=>{ if(i===3) e.post={...e.post,buffer_frames:e.pre.frames}; },
 (d,e,i)=>{ if(i===2) e.commit='a'.repeat(40); },
 (d,e,i)=>{ if(i===7) e.status='take captured'; },
 (d,e,i)=>{ if(i===5) e.stage=4; },
 (d,e,i)=>{ if(i===4) delete d.gates['initial-quiet']; },
 ]) assert.throws(()=>proposal(fixture(t,tuples[0],bad)));
 assert.throws(()=>proposal(fixture(t,[...tuples[0].slice(0,4),'REAPER Scanner'])),/mismatch/);
 const f=path.join(first.base,'fixture-1','B.f32');
 writeFileSync(f,readFileSync(f).toString('utf8')+'tamper');
 assert.throws(()=>proposal(first),/artefact/);
});

test('Live/Bitwig qualification-only exact names and format',t=>{
 for(const v of ['BitwigPluginHost-','BitwigPluginHost-x86_64','BitwigAudioEngine-a scanner','Bitwig Studio']) assert.throws(()=>proposal(fixture(t,['macOS 24A23','Bitwig','VST3',2,v])));
 assert.throws(()=>proposal(fixture(t,['macOS 24A23','Ableton Live','VST3',2,'Live Scanner'])));
 assert.throws(()=>proposal(fixture(t,['Windows 10.0.19045.4','Bitwig','VST3',2,'BitwigPluginHost-x64'])));
 assert.throws(()=>proposal(fixture(t,['macOS 24A23','Bitwig','AAX',3,'BitwigPluginHost-x64'])));
});
