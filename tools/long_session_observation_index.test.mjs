import test from 'node:test';
import assert from 'node:assert/strict';
import {summarize,knownCaps} from './long_session_observation_index.mjs';
const f=(n,extra={})=>({elapsedSec:n,sessionId:'anonymous-A',...extra});
const metric=(result,k)=>result.metrics.find(m=>m.field===k);
test('8 hours of one-second observations, source-cap bookkeeping only',()=>{
 const rows=Array.from({length:28801},(_,i)=>f(i,{meter10Hz:Math.min(i*10,6000),meter1Hz:Math.min(i,7200),meterPoint1Hz:Math.min(Math.floor(i/10),8640),recoverableBackupPairs:Math.min(Math.floor(i/600),10),materialEntries:Math.min(i,192)}));
 const result=summarize(rows);
 assert.equal(result.elapsedSec,28800);assert.equal(result.samples,28801);assert.equal(metric(result,'meter10Hz').peak,6000);
 assert.equal(metric(result,'meter1Hz').peak,7200);assert.equal(metric(result,'meterPoint1Hz').peak,2880);
 assert.equal(metric(result,'recoverableBackupPairs').peak,10);assert.equal(metric(result,'rssBytes').state,'unobserved');
 assert.equal(result.releaseGrade,'not_assessed');
});
test('500 open/close cycles, count and memory observations are independent',()=>{
 const rows=Array.from({length:1001},(_,i)=>f(i,{openEditorCount:i%2,rssBytes:4000+i}));
 const result=summarize(rows);assert.equal(metric(result,'openEditorCount').last,0);
 assert.equal(metric(result,'rssBytes').delta,1000);assert.equal(metric(result,'rssBytes').knownCap,null);
});
test('50 project changes: source cache, retained backups and unknown files stay distinct',()=>{
 const rows=Array.from({length:51},(_,i)=>f(i,{sourceCacheEntries:Math.min(i,3),recoverableBackupPairs:Math.min(i,10),unknownBackups:i}));
 const result=summarize(rows);assert.equal(metric(result,'sourceCacheEntries').peak,3);
 assert.equal(metric(result,'recoverableBackupPairs').peak,10);assert.equal(metric(result,'unknownBackups').delta,50);
});
test('over cap, incomplete sample and missing field differentiated',()=>{
 const r=summarize([f(0,{meter10Hz:10,seriesBytes:1}),f(1,{meter10Hz:6001})]);
 assert.equal(metric(r,'meter10Hz').state,'reported_over_source_cap');assert.equal(metric(r,'seriesBytes').state,'partial_observation');assert.equal(metric(r,'privateBytes').state,'unobserved');
});
test('stale time, mixed process, negative observation rejected',()=>{
 assert.throws(()=>summarize([f(0),f(0)]));assert.throws(()=>summarize([f(0),{...f(1),sessionId:'other'}]));
 assert.throws(()=>summarize([f(0,{tempBytes:-1})]));
 assert.equal(knownCaps.materialBytesMax,150*1024*1024);
});
