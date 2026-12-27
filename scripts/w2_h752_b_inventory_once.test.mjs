import test from 'node:test'; import assert from 'node:assert/strict'; import fs from 'node:fs';
const root=new URL('../',import.meta.url);
const source=(p)=>fs.readFileSync(new URL(p,root),'utf8');
const km='crates/kirin_measure/src/';
test('live candidate role scan uses one opened snapshot and one owner probe',()=>{
 for(const f of ['pre_candidates.rs','post_candidates.rs']){
  const text=source(km+f);
  assert.match(text,/read_candidate_with_modified/);
  assert.match(text,/snapshot_parsed_owner_is_live_pair_choice/);
  assert.doesNotMatch(text,/snapshot_file_is_live_pair_choice\(/);
 }
});
test('the POST operation group broadcasts from its one POST inventory, not a second scan',()=>{
 const t=source(km+'pair_operation_group.rs');
 assert.match(t,/broadcast_scope_from_candidates\(&all_candidates,/);
 assert.doesNotMatch(t,/enumerate_live_post_pair_candidates_for_broadcast_scope\(/);
});
test('exact owner claims resolve against the current operation inventory, not a per-claim PRE directory scan',()=>{
 const t=source(km+'pair_operation_group.rs');
 assert.match(t,/resolve_owned_claim_from_pair_inventory\(/);
 assert.match(t,/let all_pre = enumerate_pre_pair_inventory\(kirin_root\);/);
 assert.match(t,/live_post_candidates_from_pre_inventory\(/);
 // The explicit selection still calls a newly read inventory in pairing_scope.
 const q=source(km+'pairing_scope.rs')+source(km+'pairing_scope/inventory.rs');
 assert.match(q,/select_live_pre_pair_choice_from_inventory\(/);
 assert.match(q,/&enumerate_live_pre_pair_choices\(kirin_root\)/);
});

test('ownership scope and legacy name resolution project the same opened PRE/POST inventories',()=>{
 const a=source(km+'pre_pair_inventory.rs'), b=source(km+'post_pair_inventory.rs');
 for (const t of [a,b]) {
  assert.match(t,/read_candidate_with_modified/); assert.match(t,/snapshot_candidate_presence/);
  assert.doesNotMatch(t,/fs::read_to_string|fs::read\(/);
 }
 const l=source(km+'pairing_scope/legacy_inventory.rs');
 assert.match(l,/valid_named\(pre,\s*name\)/);
 assert.match(l,/scoped_dirs\(pre,\s*non_bypassed_post,\s*project\)/);
 assert.doesNotMatch(l,/enumerate_active_|read_candidate|read_dir|resolve_published_pair_claim_for_arm\(/);
});
