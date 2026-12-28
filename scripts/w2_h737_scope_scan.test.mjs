import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const root='crates/kirin_measure/src/';
const read=f=>fs.readFileSync(root+f,'utf8');
test('derive strict scope from same inventory without a second filesystem scan',()=>{
 const s=read('pair_operation_group.rs');
 for(const kind of ['active','live']){
  const a=s.indexOf('pub fn enumerate_'+kind+'_post_pair_candidates_for_operation_group(');
  const z=s.indexOf('\n}',a);
  const body=s.slice(a,z);
  if(kind==='active'){
   assert.equal([...body.matchAll(/enumerate_active_post_pair_candidates\(kirin_root\)/g)].length,1);
   assert.match(body,/broadcast_scope_from_candidates\(&all_candidates, current_daw_session_id, host_process_id\)/);
  }else{
   assert.equal([...body.matchAll(/enumerate_post_pair_inventory\(kirin_root\)/g)].length,1);
   assert.match(body,/live_post_candidates_from_pre_inventory\([\s\S]*post\.live/);
   const helper=s.slice(s.indexOf('fn live_post_candidates_from_pre_inventory('),s.indexOf('fn resolve_claim('));
   assert.match(helper,/broadcast_scope_from_candidates\(&all_candidates, current_daw_session_id, host_process_id\)/);
   assert.doesNotMatch(helper,/enumerate_(?:active|live)_post_pair_candidates\(kirin_root\)/);
  }
  assert.doesNotMatch(body,/enumerate_(?:active|live)_post_pair_candidates_for_broadcast_scope\(/);
 }
});
test('scope filter retains single-project fallback and exact session/host behavior',()=>{
 const s=read('post_candidate_scope.rs');
 assert.match(s,/if !daw_session_id.is_empty\(\)[\s\S]+same_host_single_project_candidates\(candidates, host_process_id\)/);
 assert.match(s,/projects\.len\(\) == 1/);
 assert.match(s,/broadcast_scope_matches\(candidate, daw_session_id, host_process_id\)/);
 const p=read('pair_operation_group.rs');
 assert.match(p,/strict_paths.contains\(&candidate.path\)[\s\S]+candidate.host_process_id == Some\(host_process_id\)[\s\S]+claims_visible_pre/);
});
