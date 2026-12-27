import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, writeFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { createHash } from 'node:crypto';
import { plan, judge } from './device_round.mjs';
const row=(n,id,area,status='未確認')=>({row:n,id,area,status,kind:'リリース検証',condition:'同一候補・当回・実機',target:'test'});
const input={sourceSha256:'table-A',rows:[row(1,'M-MR-A1','Measure'),row(2,'M-MR-A2','Measure','実機確認済'),row(3,'M-MR-A3','Measure'),row(4,'M-MR-G2','Measure'),row(5,'A-MR-4','APP'),row(6,'M-MC-A1','Measure','対象外（Mac Cubase）'),row(7,'M-MP-S1','Measure'),row(8,'M-MP-A1','Measure'),row(9,'M-MP-G1','Measure'),row(10,'A-MP-1','APP')]};
test('pending rows remain exact, related rows group, 12 host cards, max45 minutes',()=>{
 const p=plan(input); assert.equal(p.measure,6);assert.equal(p.app,2);assert.equal(p.unassigned.length,0);
 assert.equal(new Set(p.cards.map(c=>c.code)).size,12);assert.ok(p.cards.every(c=>c.minutes<=45));
 const c=p.cards.find(c=>c.code==='MR');assert.deepEqual(c.stages.find(s=>s.mode==='A').rows.map(r=>r.row),[1,3]);
 assert.equal(p.cards.filter(c=>c.code==='MP').length,2);
 assert.equal(p.cards.find(c=>c.code==='WA').stages.length,0);
 assert.equal(p.savings.find(s=>s.code==='MR'&&s.mode==='A').estimatedMinutesSaved,20);
});
test('retry cannot omit locally asserted pass or wrong table version',()=>{
 const observations=[{row:1,id:'M-MR-A1',supervisorConfirmed:true,supervisorRecord:'review',sourceSha256:'table-B'},{row:3,id:'M-MR-A3',supervisorConfirmed:true,supervisorRecord:'review',sourceSha256:'table-A'},{row:4,id:'M-MR-G2',pass:true,sourceSha256:'table-A'}];
 const p=plan(input,{retry:true,observations});assert.equal(p.measure,5);
 assert.deepEqual(p.cards.find(c=>c.code==='MR').stages.find(s=>s.mode==='A').rows.map(r=>r.row),[1]);
});
test('judge verifies bytes and row identity but never issues pass',()=>{
 const d=mkdtempSync(join(tmpdir(),'round-'));
 try{
  const bytes=JSON.stringify({schema_version:1,hypha_version:'v-fixed',daw:'REAPER',results:[{id:'test'}]});writeFileSync(join(d,'run.hyphameasure'),bytes);const sha256=createHash('sha256').update(bytes).digest('hex');
  const base={row:1,id:'M-MR-A1',sourceSha256:'table-A',candidate:'v-fixed',run:'run1',host:'REAPER',observed:'entry displayed',criterion:'同一候補・当回・実機',files:[{path:'run.hyphameasure',sha256}]};
  assert.equal(judge(input,[base],d)[0].decision,'主管照合候補（合格未確定）');
  assert.equal(judge(input,[{...base,id:'wrong'}],d)[0].decision,'不足');
  assert.equal(judge(input,[{...base,files:[{path:'run.hyphameasure',sha256:'wrong'}]}],d)[0].decision,'不足');
  assert.equal(judge(input,[{...base,files:[{path:'../outside',sha256}]}],d)[0].decision,'不足');
 }finally{rmSync(d,{recursive:true,force:true});}
});
test('corrupt measure and empty CSV never produce a complete evidence row',()=>{
 const d=mkdtempSync(join(tmpdir(),'round-'));
 try{
  const files=[];
  for(const [path,bytes] of [['x.hyphameasure','{}'],['x.csv','only_header']]){
   writeFileSync(join(d,path),bytes);files.push({path,sha256:createHash('sha256').update(bytes).digest('hex')});
  }
  const got=judge(input,[{row:1,id:'M-MR-A1',sourceSha256:'table-A',candidate:'v-fixed',run:'run1',host:'REAPER',observed:'entry displayed',criterion:'同一候補・当回・実機',files}],d)[0];
  assert.equal(got.decision,'不足');assert.ok(got.missing.includes('測定原本構造未確認'));assert.ok(got.missing.includes('CSVデータ行なし'));
 }finally{rmSync(d,{recursive:true,force:true});}
});
