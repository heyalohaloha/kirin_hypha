import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const src=f=>readFileSync('juce_shell/src/'+f,'utf8');
test('one menu-local label index and ownership index instead of per-row scans; click revalidation unchanged',()=>{
 const h=src('HyphaPairLabels.h'),m=src('PluginEditorMenu.cpp'),a=src('CandidateCompareMenu.h'),p=src('PluginProcessorCandidates.cpp');
 assert.match(h,/class MenuLabelIndex/);
 assert.match(h,/class ClaimIndex/);
 for(const f of [m,a]){
  assert.match(f,/MenuLabelIndex (?:labelsIndex|labelIndex) \(/);
  assert.match(f,/ClaimIndex claimIndex \(/);
  assert.match(f,/claimIndex\.claimed\(/);
  assert.match(f,/labelIndex\.label \(/);
 }
 assert.match(m,/claimedByOtherPost \(\*chosen, processorRef.instanceId\(\), claims\)/);
 assert.match(p,/ClaimIndex claimIndex \(ownId, claims\)/);
 assert.match(p,/available != 1 \|\| ! sameCandidate/);
});
test('one host identity index preserves unknown/ambiguous track position',()=>{
 const r=src('live_compare/ReaperCandidateNames.h');
 assert.match(r,/std::map<juce::String, const ReaperCandidateName\*> byInstance/);
 assert.match(r,/if \(!inserted\) it->second = nullptr/);
 assert.match(r,/found != byInstance.end\(\) && found->second != nullptr/);
});

test('operation group indexes the same invocation-local visible rows; exact ID precedence and strict host gate remain',()=>{
 const r=readFileSync('crates/kirin_measure/src/pair_operation_group.rs','utf8');
 assert.match(r,/struct VisiblePreIndex/);
 assert.match(r,/\*count = \(\*count \+ 1\).min\(2\)/);
 assert.match(r,/return self.ids.contains\(instance_id\)/);
 assert.match(r,/self.names.get\(name\) == Some\(&1\)/);
 assert.match(r,/candidate.host_process_id == Some\(host_process_id\)\s*&& visible.claims_visible_pre\(candidate\)/);
 assert.match(r,/resolve_claim\(&scope, &all_pre, &post.non_bypassed, &candidate\)/);
});
test('display message clarifies reserved Record slots; canonical 12-pair sentinel untouched',()=>{
 const p=src('PluginProcessor.cpp'),j=src('HyphaJapaneseNotices.cpp');
 const rust=readFileSync('crates/kirin_hypha_ffi/src/lib.rs','utf8');
 assert.match(p,/notice == "Maximum 12 pairs reached"/);
 assert.match(p,/12 Record slots full\. End one or wait\./);
 assert.match(j,/録音枠上限12組/);
 assert.match(rust,/Some\("Maximum 12 pairs reached"\)/);
});

test('one scan-local exact PRE duplicate index preserves fail-closed uncertainty and entry limits',()=>{
 const p=readFileSync('crates/kirin_measure/src/pair_preview.rs','utf8');
 assert.match(p,/let mut seen_ids = BTreeSet::new\(\)/);
 assert.match(p,/if !seen_ids.insert\(pre.instance_id.clone\(\)\) \{\s*return Err\(Stop::Uncertain\)/);
 assert.match(p,/out.candidates.len\(\) == MAX_CANDIDATES/);
 assert.match(p,/pre.host_process_id == 0 \|\| pre.watch_owner_id.is_empty\(\)/);
 assert.match(p,/self.stopped.is_some\(\) \|\| self.root_identity.is_none\(\)/);
});
