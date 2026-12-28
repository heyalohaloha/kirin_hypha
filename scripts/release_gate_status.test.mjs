import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';import os from 'node:os';import path from 'node:path';import crypto from 'node:crypto';
import {status} from './release_gate_status.mjs';
import {spawnSync} from 'node:child_process';
import {fileURLToPath} from 'node:url';
import {applicableHost} from './ls_release/hypha_release_light_policy.mjs';
import {STAGES} from './ls_release/release_stages.mjs';
const commit='a'.repeat(40);
test('no evidence, partial, different commit, retained exact bytes',t=>{
 const root=fs.mkdtempSync(path.join(os.tmpdir(),'hypha-gate-test-'));t.after(()=>fs.rmSync(root,{recursive:true,force:true}));
 const f=path.join(root,'proof');fs.writeFileSync(f,'proof');const fact={path:f,sha256:crypto.createHash('sha256').update('proof').digest('hex')};
 assert.equal(status(null,commit).filter(x=>x.status==='MISSING').length,14);
 const state={candidate:{commit},stages:{ci:{status:'PASS',facts:[fact]}}};
 assert.equal(status(state,commit).filter(x=>x.status==='RETAINED_FILE_MATCH').length,1);
 assert.equal(status(state,'b'.repeat(40)).find(x=>x.stage==='ci').status,'WRONG_COMMIT');
 for(const stage of STAGES)state.stages[stage]={status:'PASS',facts:[fact]};
 assert.equal(status(state,commit).filter(x=>x.status==='RETAINED_FILE_MATCH').length,14);
 assert.deepEqual(status(state,commit),status(state,commit));
 fs.writeFileSync(f,'changed');assert.equal(status(state,commit).filter(x=>x.status==='HASH_MISMATCH').length,14);
});
test('Bitwig only VST3 on Mac and Windows',()=>{
 for(const os of ['macos','windows']){assert.equal(applicableHost('Bitwig',os,'VST3'),true);assert.equal(applicableHost('Bitwig',os,'AU'),false);assert.equal(applicableHost('Bitwig',os,'AAX'),false);}
});

test('explicit missing state path reports 14 missing gates',t=>{
 const root=fs.mkdtempSync(path.join(os.tmpdir(),'hypha-gate-missing-'));t.after(()=>fs.rmSync(root,{recursive:true,force:true}));
 const args=[fileURLToPath(new URL('./release_gate_status.mjs',import.meta.url)),'--commit',commit,'--state',path.join(root,'missing.json')];
 const a=spawnSync(process.execPath,args,{encoding:'utf8'});
 assert.equal(a.status,0);assert.equal(a.stdout.split('No state file').length-1,14);
 const b=spawnSync(process.execPath,args,{encoding:'utf8'});assert.equal(b.stdout,a.stdout);
});
