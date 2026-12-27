import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,writeFileSync,symlinkSync,rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {createHash} from 'node:crypto';
import {status} from './release_gate_status.mjs';
const digest=b=>createHash('sha256').update(b).digest('hex');
const commit='a'.repeat(40);
const only=(fact)=>status({candidate:{commit},stages:{ci:{status:'PASS',facts:[fact]}}},commit).find(x=>x.stage==='ci');
test('status reports only retained plain diagnostic bytes, not a new approval',()=>{
 const d=mkdtempSync(join(tmpdir(),'h604-status-'));
 try{const p=join(d,'ordinary-diagnostic.txt'),b=Buffer.from('original diagnostic');writeFileSync(p,b);
 const fact={path:p,sha256:digest(b),bytes:b.length};assert.equal(only(fact).status,'RETAINED_FILE_MATCH');assert.match(only(fact).reason,/not a new approval/);
 assert.equal(only({...fact,bytes:b.length+1}).status,'HASH_MISMATCH');
 writeFileSync(p,'different partial diagnostic');assert.equal(only(fact).status,'HASH_MISMATCH');
 }finally{rmSync(d,{recursive:true,force:true});}
});
test('empty and nonregular alias must not represent retained nonempty original diagnostic',()=>{
 const d=mkdtempSync(join(tmpdir(),'h604-status-'));
 try{
  const p=join(d,'empty.txt');writeFileSync(p,'');assert.equal(only({path:p,sha256:digest('')}).status,'UNVERIFIED');
  const r=join(d,'ordinary.txt');writeFileSync(r,'ordinary');const link=join(d,'alias.txt');symlinkSync(r,link);
  assert.equal(only({path:link,sha256:digest('ordinary')}).status,'UNVERIFIED');
  assert.equal(only({path:r,sha256:'invalid'}).status,'UNVERIFIED');
 }finally{rmSync(d,{recursive:true,force:true});}
});
