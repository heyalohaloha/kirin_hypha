import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
const home=process.env.N1653_PASSIVE_ROOT??new URL('../../../',import.meta.url);
const read=f=>readFileSync(new URL('juce_shell/'+f, home),'utf8');
const s=read('src/HyphaObservatoryMeasure.h');
const part=s.slice(s.indexOf('juce::String signalStartNotice'),s.indexOf('juce::String signalMenuStartLabel'));
const manual=read('src/measure/MeasurePlanControlsLayout.h');
test('empty plan and read-only selected plan are different ordinary cases',()=>{
  assert.match(part,/if \(! hasSelectedPlan\(\)\) return i18n::tr \("Select the measurement plan again"\)/);
  assert.match(part,/if \(selectedSignal\(\).passive\(\)\)/);
  assert.doesNotMatch(part,/if \(! hasSelectedPlan\(\) \|\| selectedSignal\(\).passive\(\)\)/);
});
test('menu copy is one line but preserves the saved-result reason; panel uses already localized full reason',()=>{
  assert.match(part,/menu\s*\? (?:measure_face::)?MeasureLayout::compactBlockText \("BLOCKED PLAN LISTEN ONLY"\)\s*: (?:measure_face::)?MeasureLayout::blockText \("BLOCKED PLAN LISTEN ONLY"\)/);
  assert.match(part,/return menu \? text.replace \("\\n", " \/ "\) : text/);
  assert.match(manual,/! actionablePlan \? i18n::tr \("This SIGNAL plan only reads a saved result. Choose a measurement plan to start."\)/);
  const dictionary=read('src/HyphaJapaneseObservatory.cpp');
  assert.match(dictionary,/保存結果の確認用\\n測定用の計画を選択/);
});
test('both ordinary UI producers still call the same display method, not a new action',()=>{
  const entry=read('src/PluginEditorOperations.cpp');
  assert.match(entry,/showActionRefusal \(observatoryView.signalStartNotice \(false,/);
  assert.match(entry,/signalStartNotice \(true, processorRef.signalProductTransientBlock\(\)\), ready\)/);
  assert.match(part,/MeasureLayout::preferObservedAaxBlock/);
  assert.doesNotMatch(part,/signalUserCanStart|requestProductStart|setSignalControls/);
});
