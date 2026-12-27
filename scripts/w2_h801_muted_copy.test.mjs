import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const read = p => readFileSync(new URL('../'+p,import.meta.url),'utf8').replace(/\r\n/g,'\n');
const layout=read('juce_shell/src/measure/MeasureLayout.h')+read('juce_shell/src/measure/MeasureLayoutAutoInventoryTextPart.h');
const ja=read('juce_shell/src/HyphaJapaneseMeasureStops.cpp');
const stopped=read('juce_shell/src/measure/AutoEndCopy.h');
test('five new surfaces retain exact action and bilingual source',()=>{
 for(const s of ['Earlier tests still mute output.\\nAdd one POST; restore output.','Restore output via a new POST','Earlier measurements still mute the output. Add one new POST. Lower the monitor level, then choose Release SIGNAL output now in MENU. Wait for Start.']){
   assert.ok(layout.includes(s),s);assert.ok(ja.includes(s),s);
 }
 assert.ok(stopped.includes('Measurement stopped: earlier tests still mute the output.'));
 assert.ok(stopped.includes('前の測定の消音が残っているため、測定を停止しました。'));
 const refusal='Output cannot be restored while measuring. Press Stop first, then follow the mute notice.';
 assert.ok(read('juce_shell/src/measure/MeasureReleaseHint.h').includes(refusal));
 assert.ok(ja.includes(refusal));
});
test('first reason, then actionable next step, including accessibility',()=>{
 const controls=read('juce_shell/src/measure/MeasurePlanControlsLayout.h');
 assert.match(controls,/autoEndReason \(cutKind, japanese, saved\.endChannels\) \+ "\\n"\s*\+ measure_face::autoEndNextStep/);
 assert.match(controls,/if \(! askBuffer && cut\)\s*\{[\s\S]*const auto controlReason = reason[\s\S]*runAuto.setDescription \(controlReason\);\s*runAuto.setTooltip \(controlReason\);/);
 assert.match(stopped,/if \(! ready && why.isNotEmpty\(\)\) return why;/);
 assert.match(stopped,/if \(! ready\)[\s\S]*Wait until/);
});
test('manual and menu distinguish new POST, wait and measuring refusal',()=>{
 const en=read('docs/manual/measure_stopped.md'), jp=read('docs/manual/measure_stopped.ja.md');
 assert.match(en,/insert one new POST, lower the monitor level, choose \*\*Release SIGNAL output now\*\* in MENU, then wait until \*\*Start measurement\*\* or the displayed confirmation button/);
 assert.match(jp,/新しいPOSTを1つ挿し、モニターの音量を下げ、メニューの \*\*今すぐ通常の出力に戻す\*\* を選び、\*\*測定開始\*\* または表示された確認ボタン/);
 assert.match(read('juce_shell/src/PluginEditorOperations.cpp'),/if \(isPost && \(processorRef.signalUserGeneration\(\) != 0 \|\| processorRef.signalMuteWaiting\(\)\)\)[\s\S]*menu.addItem \(signalReleaseAction, hypha::i18n::tr \("Release SIGNAL output now"\)\)/);
});
test('each display kind has a compact reason; partial rows retain full AX help',()=>{
 const section=stopped.split('inline juce::String autoEndShortReason')[1].split('inline juce::String autoEndNextStep')[0];
 assert.equal((section.match(/case AutoEndKind::\w+:/g)||[]).length,26);
 assert.match(section,/case AutoEndKind::mutedElsewhere: return say \((?:u8)?"前の測定の消音が残っています", "Earlier tests mute output"\)/);
 const painter=read('juce_shell/src/measure/AutoInventoryPainter.cpp');
 assert.match(painter,/a.endedOnItsOwn\(\) && ! view.active\(\)[\s\S]*view.shortReason.isNotEmpty\(\)[\s\S]*autoEndShortReason \(autoEndKind/);
});
