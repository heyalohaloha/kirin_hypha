import assert from 'node:assert/strict';import test from 'node:test';
import {assertProductionSourceIdentity} from './release_source_identity.mjs';
const clean={commit:'a'.repeat(40),sourceState:'clean source',dirtyEntries:[]};
test('exact approved source only, dirty and qualification-only reject',()=>{
 assert.doesNotThrow(()=>assertProductionSourceIdentity(clean,{approvedCommit:clean.commit}));
 assert.throws(()=>assertProductionSourceIdentity(clean,{approvedCommit:'b'.repeat(40)}),/differs/);
 assert.throws(()=>assertProductionSourceIdentity({...clean,dirtyEntries:['modified']}),/clean/);
 assert.throws(()=>assertProductionSourceIdentity(clean,{trialAncestor:true}),/Qualification-only/);
});

import fs from 'node:fs';
import {TRIAL_COMMITS} from './release_source_identity.mjs';
test('known qualification-only source never accepted even when requested as candidate',()=>{
 const commit=TRIAL_COMMITS[0];
 assert.throws(()=>assertProductionSourceIdentity({...clean,commit},{approvedCommit:commit}),/Qualification-only/);
});
test('approved family records each retain a source path and SHA-256',()=>{
 const s=fs.readFileSync(new URL('../../crates/kirin_measure/src/measure_probe_qualification.rs',import.meta.url),'utf8');
 const table=s.split('const APPROVED_FAMILIES:')[1].split('];')[0];
 const rows=[...table.matchAll(/ApprovedFamily\s*\{([\s\S]*?)\}/g)].map(m=>m[1]);
 assert.ok(rows.length>0);
 for(const row of rows){assert.equal((row.match(/\b[a-f0-9]{64}\b/g)||[]).length,1);assert.equal((row.match(/"[^"\n]+\.(?:md|json|tsv)"/g)||[]).length,1);}
});
