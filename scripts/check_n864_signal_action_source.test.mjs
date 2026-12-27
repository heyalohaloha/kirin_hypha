import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';
const source=p=>readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
const menu=source('PluginEditorOperations.cpp');
const view=source('HyphaObservatoryMeasure.h');
test('normal menu shows current confirmation or the next action; qualification is unchanged',()=>{
  const region=menu.split('const bool ready = processorRef.signalUserCanStart()')[1].split('if (isPost && observatoryView.autoPresented()')[0];
  assert.match(region,/canRequestProductStart \(false/);
  assert.match(region,/defined \(KIRIN_HYPHA_U07Q\)[\s\S]+SIGNAL measurement is not ready[\s\S]+#else/);
  assert.match(region,/ready \? observatoryView.signalMenuStartLabel\(\)\s*: observatoryView.signalStartNotice \(true, processorRef\.signalProductTransientBlock\(\)\), ready/);
  assert.match(view,/repeatPlan.getButtonText\(\)[\s\S]+repeatPlan.isVisible\(\)[\s\S]+label != i18n::tr \("REMEASURE"\)/);
  assert.match(source('measure/MeasurePlanControlsLayout.h'),/repeatPlan.setButtonText \(askBuffer \? bufferLabel : confirm && ! autoPresented\(\) \? prompt : i18n::tr \(\"REMEASURE\"\)\)/);
});
test('a plan-less/changed route, observed blocker, and transient not-ready have actionable localized help',()=>{
  assert.match(view,/! hasSelectedPlan\(\)\) return i18n::tr \("Select the measurement plan again"\);[\s\S]+selectedSignal\(\).passive\(\)/);
  assert.match(view,/const juce::String currentReason \(current == nullptr \? "" : current\);\s*const auto code = \(measure_face::MeasureLayout::preferObservedAaxBlock \(currentReason\) \|\| measure_face::preferObservedPlaybackNotice \(currentReason\.toRawUTF8\(\)\)\) \? currentReason : measureCopyCode \(measureBlockCode\(\)\);\s*if \(! code\.startsWith \("BLOCKED "\) \|\| code == "BLOCKED ADMISSION"\) return refusalText \(false\)/);
  assert.match(view,/i18n::tr \(measure_face::MeasureLayout::blockText \(code\)\)/);
  assert.match(view,/i18n::tr \(measure_face::MeasureLayout::compactBlockText \(code\)\)[\s\S]+fromLastOccurrenceOf/);
  assert.match(menu,/signalMenuSelectionExpired[\s\S]+requestProductStart \(false, generation, modeRevision\)[\s\S]+signalStartNotice \(false, processorRef\.signalProductTransientBlock\(\)\)/);
  assert.match(source('HyphaJapaneseObservatory.cpp'),/Select the measurement plan again/);
});
test('the rejection notice is not used by Stop or Release; only Release of an inherited mute needs no generation',()=>{
  const request=menu.split('void KirinHyphaEditor::requestSignal')[1].split('void KirinHyphaEditor::showOperationsMenu')[0];
  assert.match(request,/requestProductStart \(false, generation, modeRevision\)[\s\S]+return;[\s\S]+handleSignalUserAction \(action, generation\)/);
  assert.match(source('PluginProcessorService.cpp'),/\(expectedGeneration == 0 && action != Action::releaseQuietTail\) \|\| expectedGeneration != signalUserGeneration\(\)\) return false/);
  assert.match(source('signal/ProductLogicAutoPressController.h'),/request.generation != signalUserGeneration\(\)[\s\S]+! sameSelection \(\*request.signal, \*productPlan\)/);
});

test('stored partial SIGNAL reason keeps its original numeric suffix and safe next action',()=>{
 const painter=source('measure/SignalPlanPainter.cpp');
 const keys=source('measure/SignalTerminalStatus.h');
 assert.match(painter,/snapshot.status.substring \(static_cast<int> \(terminalReason.size\(\)\)\)/);
 assert.match(painter,/snapshot.takeInterrupted && snapshot.results.empty\(\)/);
 assert.match(keys,/if \(key == "PARTIAL NEED PINK"\) return "Partial result: select pink noise/);
 assert.match(source('HyphaJapaneseAnalysis.cpp'),/PARTIAL NEED PINK", u8"一部欠測：ピンク選択/);
});


test("visible explicit SIGNAL setup action reports host recording without waking the audio route", () => {
    { const x=readFileSync(new URL("../juce_shell/src/PluginEditorOperations.cpp",import.meta.url),"utf8"); for (const s of ["Stop recording to set up SIGNAL", "if (processorRef.isRecording())", "informationBlockedByBlind() || ! isVisible()"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/HyphaJapaneseNotices.cpp",import.meta.url),"utf8"); for (const s of ["録音を停止してからSIGNALを設定"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginEditor.cpp",import.meta.url),"utf8"); for (const s of ["Direct user-action feedback must remain visible", "short acknowledgement is the lowest-priority informational state"]) assert.ok(x.includes(s), s); }
});
