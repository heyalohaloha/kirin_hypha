import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readSplitSource as readFileSync} from './h830/read_split_source.mjs';
const p = name => readFileSync(new URL('../juce_shell/src/'+name, import.meta.url),'utf8');
const view=p('HyphaObservatoryMeasure.h'), actions=p('measure/MeasureActions.h'),
      surface=p('measure/ResultInventorySurface.h'), ops=p('PluginEditorOperations.cpp');
const guard = /bool refuseBusyMeasureSwitch\(\)[\s\S]*?if \(! measureBusy\(\)\) return false;[\s\S]*?onActionNotice \(i18n::tr \("Measuring\. Press Stop first to switch\."\)\);[\s\S]*?return true;/;
test('AUTO / SOUND / SIGNAL changes guarded before mutation, selected toggle restored',()=>{
 assert.match(view,guard);
 assert.match(view,/for \(auto\* button : \{ &measureAuto, &measureSound, &measureSignal \}\)[\s\S]*?if \(displayedMeasureMode == mode\) return;\s*if \(refuseBusyMeasureSwitch\(\)\)[\s\S]*?displayedMeasureMode == 1u \? measureSound : displayedMeasureMode == 2u \? measureSignal : measureAuto;\s*selected.setToggleState \(true, juce::dontSendNotification\);\s*return;[\s\S]*?adoptMeasureMode \(mode\);\s*if \(onMeasureModeChanged\) onMeasureModeChanged \(mode\);/);
});
test('mouse and keyboard accessibility all flow through guard before any result selection',()=>{
 assert.match(surface,/bool activateCurrent\(\)[\s\S]*?owner.selectResult \(row->origin\)/);
 assert.match(surface,/void mouseUp[\s\S]*?owner.selectResult \(\*point\)/);
 assert.match(actions,/bool selectResult \(measure_face::PointId id\)\s*\{\s*if \(autoPresented\(\) && refuseBusyMeasureSwitch\(\)\) return false;\s*if \(! autoPresented\(\) \|\| ! measurement.selectResult \(id\)\)\s*\{\s*changedMeasureChoice\(\);\s*return false;/);
});
test('MENU route cannot jump direct to SIGNAL during a measurement',()=>{
 assert.match(ops,/if \(result == openSignalSetupAction\)[\s\S]*?if \(! observatoryView.measurePanelVisible\(\) \|\| observatoryView.refuseBusyMeasureSwitch\(\)\) return;\s*cancelMeasureResultFile\(\);\s*observatoryView.restoreMeasureMode \(2u\);\s*processorRef.setMeasureModePreference \(2u\);/);
});
test('confirmation presses not blocked; finished runs inactive; SIGNAL checks own native stages',()=>{
 assert.match(actions,/bool measureBusy\(\) const[\s\S]*?measurement.active\(\)[\s\S]*?SessionStage::preparing[\s\S]*?state.status == "PRESS" \|\| state.status.startsWith \("PRESS "\)/);
 const layout=p('measure/MeasureLayout.h'), controller=p('signal/ProductController.cpp');
 assert.match(layout,/bool active\(\) const noexcept[\s\S]*?SessionStage::measuring \|\| stage == SessionStage::refining\s*\|\| stage == SessionStage::history \|\| stage == SessionStage::preparing;/);
 assert.match(controller,/state.owns\)\s*\{ label = "POST MUTE";\s*stage = Stage::measuring; \}/);
 assert.match(controller,/state.started\)\s*\{ label = "CHECKING";\s*stage = Stage::preparing; \}/);
});
test('message has actual Japanese Stop button label',()=>{
 assert.match(p('HyphaJapaneseMeasureStops.cpp'),/Measuring\. Press Stop first to switch\.", u8"測定中です。切り替えるには先に「停止」を押します。"/);
});
test('other domain preference does not trigger mode invalidation, normal processor service remains',()=>{
 const proc=p('PluginProcessorDisplayState.cpp');
 const domain=proc.slice(proc.indexOf('void KirinHyphaProcessorBase::setObservatoryDomainPreference'),proc.indexOf('void KirinHyphaProcessorBase::setObservatoryTargetPreference'));
 assert.doesNotMatch(domain,/invalidateForNativeRelease|setMeasureModePreference/);
 assert.match(p('PluginEditorNavigation.cpp'),/processorRef.setObservatoryDomainPreference[\s\S]*?observatoryView.setDomain/);
 assert.match(p('PluginProcessorService.cpp'),/serviceProductSignal\(\);/);
});
test('close, translation, scale/menu display do not call measure termination',()=>{
 const lc=p('PluginEditorLifecycle.cpp');const destructor=lc.slice(lc.indexOf('KirinHyphaEditor::~'),lc.indexOf('void KirinHyphaEditor::refreshMeasureSound'));
 assert.doesNotMatch(destructor,/invalidateForNativeRelease|setMeasureModePreference/);
 assert.doesNotMatch(p('PluginEditorLanguage.cpp'),/invalidateForNativeRelease|setMeasureModePreference/);
 assert.match(p('PluginEditorMenu.cpp'),/void KirinHyphaEditor::showSizeMenu\(\)/);
});
test('SOUND preserves its existing live capture path, not recast as stopped test',()=>{
 assert.match(p('PluginEditorLifecycle.cpp'),/const auto status = processorRef.pollMeasureSoundTyped \(sound, finish, accepted, state\)/);
 assert.match(p('PluginEditorLifecycle.cpp'),/if \(status != Status::ready\) \{ accepted = false; state = KIRIN_MEASURE_SOUND_UNAVAILABLE; sound = \{\}; \}/);
 assert.match(p('PluginEditorObservatory.cpp'),/if \(observatoryView.measureLiveSelected\(\) && ! comparisonHidden && measureFileRequest == 0\)\s*refreshMeasureSound/);
});
test('native timer remains 10 ms when prepared even with its window closed',()=>{
 assert.match(p('signal/StoppedAuMeasurePolling.h'),/if \(prepared\) return 10;/);
 assert.match(p('PluginProcessorService.cpp'),/stoppedAuMeasurePollingMs \(\s*signalMeasureCallback.hasPrepared\(\)/);
 assert.match(p('HyphaMeasureModeControls.h'),/b->setRadioGroupId \(24016, juce::dontSendNotification\)/);
});
