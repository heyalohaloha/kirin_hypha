import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
test('the current Measure mode supplies the first actual AAX reason without reading the other mode',()=>{
 const controller=read('signal/ProductController.cpp'), p=read('signal/ProductPreparationFeedback.h'), e=read('PluginEditorLifecycle.cpp');
 assert.match(controller,/#include "ProductPreparationFeedback\.h"/);
 assert.match(p,/stoppedAdmissionFeedbackForMode \(measureModePreference\(\),[^]+productSnapshot.automatic.status[^]+productSnapshot.signal.status/);
 assert.match(e,/outputStates\(\) != 0[^]+const auto latest = processorRef.stoppedMeasurePreparationFeedback\(\)[^]+preferObservedAaxBlock \(latest\)/);
 assert.match(read('measure/MeasureLayout.h'),/preferObservedAaxBlock[^]+BLOCKED AAX PLAYBACK ENGINE[^]+BLOCKED AAX MAC OUTPUT BUFFER/);
});
test('Mac Playback Engine and Windows confirmation remain distinct; no stale start waiver',()=>{
 const o=read('signal/ProductControllerObserve.h'), h=read('signal/HostBuffer.cpp'), s=read('PluginProcessorService.cpp');
 assert.match(h,/name == "Pro Tools"[^]+BufferSource::playbackEngine/);
 assert.match(o,/isWindowsProToolsAaxWithoutDeviceBufferReadback \(h\)[^]+BLOCKED AAX PLAYBACK ENGINE/);
 assert.match(s,/expectedGeneration != signalUserGeneration\(\)[^]+if \(! signalUserCanStart\(\)/);
});
