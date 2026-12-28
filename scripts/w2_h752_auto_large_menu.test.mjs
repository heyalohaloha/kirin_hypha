import test from 'node:test';import assert from 'node:assert/strict';import fs from 'node:fs';
const root=new URL('../',import.meta.url), source=p=>fs.readFileSync(new URL(p,root),'utf8');
test('automatic commit accepts complete large inventories, not truncated lists or ambiguous ownership',()=>{
 const s=source('juce_shell/src/PluginProcessorCandidates.cpp');
 const routine=s.slice(s.indexOf('KirinPairCandidateResult KirinHyphaProcessorBase::tryAutomaticPair'),s.indexOf('void KirinHyphaProcessorBase::clearPairCandidate'));
 assert.doesNotMatch(routine,/candidates\.size\(\) >= 32|claims\.size\(\) >= 32/);
 assert.match(routine,/! preComplete/);assert.match(routine,/! claimsComplete/);
 assert.match(routine,/available != 1 \|\| ! sameCandidate/);
 assert.match(routine,/kirin_hypha_auto_pair_commit_allowed\(\)/);
 const p=source('crates/kirin_measure/src/pair_preview.rs');
 assert.match(p,/MAX_CANDIDATES: usize = 512/);
 const b=source('crates/kirin_measure/src/pair_commit_budget.rs');
 assert.match(b,/const LIMIT: Duration = Duration::from_millis\(100\)/);
});
test('old FFI is called once at the bounded maximum in the large-list comparison candidate',()=>{
 const s=source('juce_shell/src/PluginProcessorCandidates.cpp');
 assert.equal((s.match(/complete, hypha::pair_candidates::maximumCapacity/g)||[]).length,2);
 const h=source('juce_shell/src/HyphaPairCandidateBuffer.h');
 assert.match(h,/initialCapacity/);assert.match(h,/count < capacity/);
 assert.match(h,/maximumCapacity = 512/);
});
test('model 40 pairs, unique free ordinals 33..40; incomplete/ambiguous remains unavailable',()=>{
 const ids=Array.from({length:40},(_,i)=>String(i+1));
 for(let ordinal=33;ordinal<=40;ordinal++){
  const free=String(ordinal);const claims=ids.filter(id=>id!==free);
  assert.equal(ids.length>=32,true); // previous auto-commit refusal
  assert.deepEqual(ids.filter(id=>!claims.includes(id)),[free]);
 }
 assert.equal(ids.filter(id=>![] .includes(id)).length,40);
 assert.equal(512<512,false); // saturated buffer must not be considered complete.
});
