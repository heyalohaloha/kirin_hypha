import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,writeFileSync,rmSync,symlinkSync,realpathSync} from 'node:fs';
import {join} from 'node:path';
import {tmpdir} from 'node:os';
import {createHash} from 'node:crypto';
import {inspectIndex,rowIds} from './release_evidence_local_index.mjs';
const candidate='a'.repeat(40), old='b'.repeat(40), time='2026-12-23T05:12:00+09:00';
const digest=b=>createHash('sha256').update(b).digest('hex');
function fixture(t){
 const root=realpathSync(mkdtempSync(join(tmpdir(),'hypha-evidence-index-')));
 t.after(()=>rmSync(root,{recursive:true,force:true}));
 writeFileSync(join(root,'evidence'),'hello');
 const doc={rows:rowIds.map(id=>({id,evidence:[]}))};
 const entry={path:'evidence',sha256:digest('hello'),sourceCommit:candidate,observedAt:time};
 function check(e){doc.rows[0].evidence=[{...entry,...e}];return inspectIndex(doc,root,candidate)[0].items[0].state;}
 return {root,doc,entry,check};
}
test('exact 40 separate rows, no evidence remains visible',t=>{
 const {root,doc}=fixture(t),res=inspectIndex(doc,root,candidate);
 assert.equal(res.length,40);assert.ok(res.every(r=>r.state==='no_evidence'&&r.releaseGrade==='not_assessed'));
});
test('matching bytes are never an acceptance result',t=>{
 const {root,doc,entry,check}=fixture(t); assert.equal(check({}),'same_candidate_bytes_only');
 assert.equal(inspectIndex(doc,root,candidate)[0].releaseGrade,'not_assessed');
});
test('missing, mismatched hash, old and unknown source separated',t=>{
 const {check}=fixture(t);
 assert.equal(check({path:'absent'}),'missing_file');assert.equal(check({sha256:digest('other')}),'sha_mismatch');
 assert.equal(check({sourceCommit:old}),'candidate_mismatch_retake');
 assert.equal(check({sourceCommit:null}),'unknown_source_commit');assert.equal(check({observedAt:null}),'missing_observation_time');
});
test('malformed row and candidate are rejected',t=>{
 const {root,doc}=fixture(t);
 assert.throws(()=>inspectIndex(doc,root,'aabb'));
 doc.rows[1].id=doc.rows[0].id;
 assert.throws(()=>inspectIndex(doc,root,candidate));
});
test('local path input does not accept traversal, external path or symlink',t=>{
 const {root,check}=fixture(t);
 symlinkSync(join(root,'evidence'),join(root,'link'));
 for (const path of ['../other','/etc/passwd','link','./evidence','a//b'])assert.equal(check({path}),'invalid_path');
});
test('multiple references do not overwrite one another or yield an acceptance',t=>{
 const {root,doc,entry}=fixture(t);doc.rows[0].evidence=[entry,{...entry,sourceCommit:old}];
 const r=inspectIndex(doc,root,candidate)[0];
 assert.deepEqual(r.items.map(x=>x.state),['same_candidate_bytes_only','candidate_mismatch_retake']);
 assert.equal(r.releaseGrade,'not_assessed');
});
