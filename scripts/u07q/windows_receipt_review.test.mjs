import {spawnSync} from 'node:child_process';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {mkdtempSync, mkdirSync, writeFileSync, readFileSync, rmSync, realpathSync, renameSync, readdirSync} from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import {reviewWindowsReceipts} from './windows_receipt_review.mjs';
const hash=x=>createHash('sha256').update(x).digest('hex');
const frozen='b9a7765f00000000000000000000000000000000';
const tuples=[
 ['macOS 24A23','REAPER','AU',1,'REAPER'],['macOS 24A23','REAPER','VST3',2,'REAPER'],
 ['macOS 24A23','Cubase','VST3',2,'Cubase 16'],['macOS 24A23','Studio Pro','AU',1,'Studio One'],
 ['macOS 24A23','Studio Pro','VST3',2,'Studio Pro'],['macOS 24A23','Pro Tools','AAX',3,'Pro Tools Developer'],
 ['Windows 10.0.19045.4','REAPER','VST3',2,'REAPER'],['Windows 10.0.19045.4','Cubase','VST3',2,'Cubase16'],
 ['Windows 10.0.19045.4','Studio Pro','VST3',2,'Studio Pro'],['Windows 10.0.19045.4','Sonar/Cakewalk','VST3',2,'Sonar'],
 ['Windows 10.0.19045.4','Pro Tools','AAX',3,'ProTools'],
];
function fixture(t,[os_build,family,wrapper,no,executable],change=()=>{},sharedRoot=null) {
 const root=sharedRoot??realpathSync(mkdtempSync(path.join(os.tmpdir(),'u07-synthetic-')));
 if(!sharedRoot)t.after(()=>rmSync(root,{recursive:true,force:true}));
 const judgment='accept/REAL_1214/U07/'+(os_build+'_'+family+'_'+wrapper).replace(/[^a-z0-9_-]/gi,'_')+'/SUPERVISOR-JUDGE.json';
 const base=path.dirname(path.join(root,judgment)); mkdirSync(base,{recursive:true});
 const format={os_build,executable,architecture:'x86_64',host_version:'1.2.3',wrapper:no,rate_hz:48000,buffer_frames:512,frames:256,channels:2,precision:32};
 const d={commit:frozen,schema:'kirin-u07-family-approval-v1',decision:'approved',approved_by:'FIXTURE ONLY',
   approved_at:'2026-12-19T12:00:00+09:00',format,wrapper,family,peak_dbfs:-20,trials:[],
   gates:Object.fromEntries(['native-binaries','host-format','initial-quiet','pre-write','post-capture','released-quiet','save-readback','positive-controls','repeatability'].map(x=>[x,'pass']))};
 for(let i=1;i<=7;i++) {
   const folder='fixture-'+i, dir=path.join(base,folder); mkdirSync(dir,{recursive:true});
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

const manifest=(receipts,commit=frozen)=>({schema:'kirin-u07q-windows-approval-input-v1',commit,receipts});
const ref=(p, [_,family,wrapper])=>({family,wrapper,judgment:p.judgment,judgmentSha:p.judgmentSha});
function complete(t) {
 const wins=tuples.filter(v=>v[0].startsWith('Windows '));
 const first=fixture(t,wins[0]);const root=first.root;
 const receipts=[ref(first,wins[0]),...wins.slice(1).map(v=>ref(fixture(t,v,()=>{},root),v))];
 return {root,expectedCommit:frozen,manifest:manifest(receipts)};
}
test('five exact Windows host+wrapper receipts yield five drafts and no qualification',t=>{
 const v=reviewWindowsReceipts(complete(t));
 assert.equal(v.qualification,false);
 assert.deepEqual(v.rows.map(r=>r.family),['REAPER','Cubase','Sonar/Cakewalk','Studio Pro','Pro Tools']);
 assert.ok(v.rows.every(r=>r.status==='review-draft-only'));
 assert.equal(v.rows.at(-1).wrapper,'AAX');
 assert.ok(v.rows.every(r=>r.draft.approval.commit===frozen));
});
test('blank rows have no approval and cannot inherit a sibling host result',t=>{
 const options=complete(t); options.manifest.receipts.shift();
 const v=reviewWindowsReceipts(options);
 assert.equal(v.rows[0].status,'missing-supervisor-receipt');
 assert.equal(v.rows[1].status,'review-draft-only');
 assert.equal(v.rows[0].draft,undefined);
});
test('foreign source receipt, Mac receipt, and interrupted evidence stay rejected',t=>{
 const options=complete(t);
 const mac=fixture(t,tuples[1],()=>{},options.root);
 options.manifest.receipts[0]=ref(mac,tuples[6]);
 options.manifest.receipts[1].judgmentSha='b'.repeat(64);
 const v=reviewWindowsReceipts(options);
 assert.match(v.rows[0].reason,/this Windows host/);
 assert.match(v.rows[1].reason,/digest mismatch/);
 const next=complete(t);
 const win=tuples[6];
 const failed=fixture(t,win,(_d,e,i)=>{if(i===4)e.interrupted=true},next.root);
 next.manifest.receipts[0]=ref(failed,win);
 assert.match(reviewWindowsReceipts(next).rows[0].reason,/not a comparable completed attempt/);
 next.manifest.commit='3'.repeat(40);
 assert.throws(()=>reviewWindowsReceipts(next),/unpinned/);
});
test('the same digest/path cannot be counted twice and Windows AAX cannot be represented by VST3',t=>{
 const a=complete(t);
 const v=a.manifest.receipts.pop();
 a.manifest.receipts[0].family='Pro Tools';
 assert.throws(()=>reviewWindowsReceipts(a),/host\/wrapper/);
 a.manifest.receipts[0].family='REAPER';
 a.manifest.receipts[0].judgment=v.judgment;
 a.manifest.receipts.push(v);
 assert.throws(()=>reviewWindowsReceipts(a),/duplicate host\/path/);
});

function runHandoffCli(options) {
 const review = fileURLToPath(new URL('./windows_receipt_review.mjs', import.meta.url));
 const input = path.join(options.root, 'FIXTURE-ONLY-review-input.json');
 writeFileSync(input, JSON.stringify(options.manifest));
 return spawnSync(process.execPath, [review, options.root, options.expectedCommit, input],
   {cwd:options.root, encoding:'utf8', timeout:10000});
}

test('existing five hosted fixtures: CLI 0 is only a draft and empty/mismatch/invalid are distinct', t=>{
 const opts=complete(t);
 const tree=()=>readdirSync(path.join(opts.root,'accept'),{recursive:true}).sort();
 const before=tree();
 const ready=runHandoffCli(opts);
 assert.equal(ready.status,0,ready.stderr);
 const v=JSON.parse(ready.stdout);
 assert.equal(v.qualification,false);
 assert.ok(v.rows.every(r=>r.status==='review-draft-only'));
 assert.equal(v.rows.at(-1).wrapper,'AAX');
 assert.deepEqual(tree(),before);

 // The supervisor supplied no REAPER receipt and a wrong digest for Cubase.
 const reaper=opts.manifest.receipts.shift();
 opts.manifest.receipts[0].judgmentSha='0'.repeat(64);
 const partial=runHandoffCli(opts);
 assert.equal(partial.status,2,partial.stderr);
 assert.deepEqual(JSON.parse(partial.stdout).rows.map(x=>x.status),
   ['missing-supervisor-receipt','not-accepted','review-draft-only','review-draft-only','review-draft-only']);
 assert.match(JSON.parse(partial.stdout).rows[1].reason,/digest mismatch/);
 assert.deepEqual(tree(),before);

 // A bad candidate on the manifest is not a failed trial; no table is emitted.
 opts.manifest.receipts.unshift(reaper);
 opts.manifest.commit='2'.repeat(40);
 const malformed=runHandoffCli(opts);
 assert.equal(malformed.status,1,malformed.stderr);
 assert.equal(malformed.stdout,'');
 assert.match(malformed.stderr,/unpinned Windows manifest/);
 assert.deepEqual(tree(),before);
});

test('existing fixture: a storage alias and evidence leaf are not the original trial folder', t=>{
 const opts=complete(t);
 const base=path.dirname(path.join(opts.root,opts.manifest.receipts[0].judgment));
 const source=path.join(base,'fixture-1');
 const storage=path.join(base,'FIXTURE-ONLY-collect-label');
 mkdirSync(storage);
 const alias=path.join(storage,'evidence');
 renameSync(source,alias); // Alias simulation in the existing fixture, no production data.
 const missing=runHandoffCli(opts);
 assert.equal(missing.status,2,missing.stderr);
 const rows=JSON.parse(missing.stdout).rows;
 assert.equal(rows[0].status,'not-accepted');
 assert.ok(rows.slice(1).every(r=>r.status==='review-draft-only'));
 renameSync(alias,source); // Exact original folder and bytes for the read-only reviewer.
 const recovered=runHandoffCli(opts);
 assert.equal(recovered.status,0,recovered.stderr);
 assert.equal(JSON.parse(recovered.stdout).qualification,false);
});
