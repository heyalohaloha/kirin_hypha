import test from 'node:test';import assert from 'node:assert/strict';
import {readLog} from './read_auto_admission.mjs';
const press=(t,o,id=1)=>`2026-12-23T09:00:${t}+09:00\tLOGIC_AUTO_PRESS\tpid=1\tpress=${id}\tcontrol_generation=2\tobservation=${o}`;
test('actual-schema observations: no invented completion',()=>{
 const r=readLog([press('00','ui_press'),press('01','native_control_accepted'),press('02','post_output_fence_observed')].join('\n'));
 assert.equal(r.rows.length,1);assert.equal(r.rows[0].observedSeconds,2);assert.equal(r.completionRate,null);
});
test('seven cases: BOM CRLF, exact press grouping, unknowns, privacy',()=>{
 const waits=['pre_not_ready','evidence_stale','passive_playing','version_mismatch','unknown_new'];
 const r=readLog('\uFEFF'+[press('00','ui_press'),press('01','ui_forwarded',2),...waits.map(c=>`2026-12-23T09:00:02+09:00\tSIGNAL_WAIT\tside=post\tcause=${c}\tms=8`),'broken'].join('\r\n'),{support:true});
 assert.equal(r.rows.length,2);assert.equal(r.rows[1].observedSeconds,null);assert.equal(r.unlinked,5);assert.equal(r.malformed,1);
 assert.equal(r.reasons.at(-1).description[1],'Unknown');assert.equal(r.rows[0].time,'09:00:00');
 assert.doesNotMatch(JSON.stringify(r),/pid|control_generation/);
 assert.equal(readLog(press('00','ui_press'),{since:'10:00'}).rows.length,0);
});
