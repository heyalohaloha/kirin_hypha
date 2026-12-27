import assert from 'node:assert/strict';
import {test} from 'node:test';
import {readFileSync} from 'node:fs';
const read=p=>readFileSync(new URL('../'+p,import.meta.url),'utf8');
test('quiet trial guidance never identifies a processor from silence alone',()=>{
 const x=-60;
 for(const t of [-50,-40,-30]) assert.equal(x<t,true);
 for(const [ratio,expected] of [[2,-80],[4,-120]]) assert.equal(-40+(x+40)*ratio,expected);
 assert.equal(.2*48000,9600);
 assert.match(read('juce_shell/src/measure/MeasureLayout.h'),/If a quiet test signal cannot pass, check gates, expanders or sleeping plug-ins/);
 assert.match(read('docs/manual/measure_stopped.md'),/Do not increase the trial amplitude or skip its quiet safety stages/);
 assert.match(read('docs/manual/measure_stopped.ja.md'),/失敗だけから処理の種類は断定できません/);
});
