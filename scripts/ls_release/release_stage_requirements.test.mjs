import assert from 'node:assert/strict';
import fs from 'node:fs';
import test from 'node:test';
import * as stages from './release_stages.mjs';
const make=()=>({inputs:{ciRun:'secret-fixture-ci',sdk:'/synthetic/private',licenseConfirmed:true,hostsReport:'/synthetic/report',lsState:''},stages:{ci:{status:'PASS'},packages:{status:'FAIL'}},releaseState:'DIAGNOSTIC'});
test('day-before plan covers all fifteen stages and distinguishes binding from verification',()=>{
 const plan=stages.describeStagePlan(make(),{until:'complete'});
 assert.deepEqual(plan.map(r=>r.stage),stages.STAGES);
 assert.equal(plan.find(r=>r.stage==='ci').inputBindings.ciRun,'bound-not-verified');
 assert.equal(plan.find(r=>r.stage==='windows').inputBindings.windowsInstallerDir,'unbound');
 assert.equal(plan.find(r=>r.stage==='packages').resume,'reconcile-retained-output');
 assert.equal(plan.find(r=>r.stage==='ls').channel,'not-required');
 assert.equal(plan.find(r=>r.stage==='github').ownerApproval,'required');
 const rendered=JSON.stringify(plan);
 for(const value of ['secret-fixture-ci','/synthetic/private','/synthetic/report']) assert.ok(!rendered.includes(value));
});
test('dry-run detail cannot turn an interrupted or incident stage into an automatic retry',()=>{
 const state=make();
 assert.equal(stages.describeStagePlan(state,{until:'complete',resumePkgStaple:true}).find(r=>r.stage==='packages').resume,'explicit-staple-validation-required');
 state.releaseState='RELEASE_INCIDENT';
 const rows=stages.describeStagePlan(state,{until:'complete'});
 assert.ok(rows.every(r=>r.resume==='incident-reconciliation-required'));
});
test('dry-run branch prints detail without constructing actual release actions',()=>{
 const src=fs.readFileSync(new URL('../release_hypha.mjs',import.meta.url),'utf8');
 const pos=src.indexOf('if (!options.execute)');
 const actions=src.indexOf('const active = actions || realActions',pos);
 assert.ok(pos>=0 && actions>pos);
 assert.match(src.slice(pos,actions),/requirements: describeStagePlan\(state, options\)/);
});
