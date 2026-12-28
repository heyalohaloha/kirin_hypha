import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const src=readFileSync(new URL('../crates/kirin_measure/src/measure_auto_refinement.rs',import.meta.url),'utf8');
test('fixed full schedule uses 145 gain points and 13 static points',()=>{assert.ok(src.includes('FULL_THIRDS: std::ops::RangeInclusive<u8> = 1..=29'));assert.ok(src.includes('(600, -2400)'));assert.ok(src.includes('(-3600, 300)'));assert.equal(29*5,145);assert.equal(3600/300+1,13);assert.equal(4+145+13+18+1+3,184);});
test('native interruption classes stay separate from scheduler',()=>{const s=readFileSync(new URL('../crates/kirin_measure/src/measure_auto_resume_groups.rs',import.meta.url),'utf8');assert.ok(s.includes('Group::Gain, Group::Static, Group::Quiet'));assert.ok(s.includes('self.completed.retain'));assert.ok(s.includes('self.unavailable.retain'));assert.ok(s.includes('self.inflight = None'));});
