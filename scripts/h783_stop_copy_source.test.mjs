import test from 'node:test'; import assert from 'node:assert/strict'; import fs from 'node:fs';
const read = n=>fs.readFileSync('juce_shell/src/measure/'+n,'utf8');
test('two cause codes still map to shared stop kind, with neutral approved full copy',()=>{
 const s=read('AutoEndCopy.h');
 assert.match(s,/case Cause::evidenceStale: case Cause::serviceGap: return AutoEndKind::screenStall/);
 assert.match(s,/測定に必要な確認が時間内に更新されなかったため、測定を停止しました。/);
 assert.match(s,/Measurement stopped: a required check was not updated in time\./);
 assert.doesNotMatch(s,/DAWの画面の処理が止まったため|The DAW's screen processing paused/);
});
test('short approved stop copy from same kind',()=>{
 const s=read('AutoEndCopy.h');
 assert.match(s,/autoEndShortReason[\s\S]*確認が更新されず停止[\s\S]*Check not updated/);
 assert.match(read('MeasurePlanControlsLayout.h'),/cut \? measure_face::autoEndShortReason \(cutKind, japanese, saved\.endChannels\)/);
});
test('next step names current button, and release/disabled conditions kept',()=>{
 const s=read('AutoEndCopy.h');
 assert.match(s,/if \(kind == AutoEndKind::screenStall\)[\s\S]*if \(onRelease\)[\s\S]*button[\s\S]*if \(! ready\)/);
 assert.match(read('MeasurePlanControlsLayout.h'),/autoEndNextStep \(cutKind, japanese, runAuto.getButtonText\(\), ready, measure_face::namesNoCause \(copyCode\) \? juce::String\(\) : why, saved.resumeOnRelease, saved.resumable && saved.continuing\)/);
});
test('compact painter makes short stop caption visible before summary without changing row count or saved detail',()=>{
 const s=read('AutoInventoryPainter.cpp');
 assert.match(s,/const bool stallCaption[\s\S]*autoEndShortReason/);
 assert.match(s,/caption = stallCaption \? view.shortReason/);
 assert.match(s,/label \(g, c, stallCaption \? caption : heading/);
 assert.match(s,/count = ! view.autoBodyIncomplete/);
});
