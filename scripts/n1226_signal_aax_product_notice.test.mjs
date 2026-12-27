import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
test('the disabled SIGNAL menu and rejection sample an AAX reason for display only',()=>{
 const ops=read('PluginEditorOperations.cpp'), view=read('HyphaObservatoryMeasure.h');
 assert.match(ops,/if \(! observatoryView.requestProductStart \(false, generation, modeRevision\)\)[^]+signalStartNotice \(false, processorRef.signalProductTransientBlock\(\)\)/);
 assert.match(ops,/signalStartNotice \(true, processorRef.signalProductTransientBlock\(\)\), ready\)/);
 assert.match(view,/if \(! hasSelectedPlan\(\)[^]+preferObservedAaxBlock \(currentReason\) \|\| measure_face::preferObservedPlaybackNotice \(currentReason.toRawUTF8\(\)\)\) \? currentReason : measureCopyCode \(measureBlockCode\(\)\)/);
 assert.match(view,/compactBlockText \(code\)/);
});
test('the real press is rechecked via visible mode/plan/revision then current processor generation',()=>{
 const req=read('measure/MeasureStartRequest.h'), native=read('PluginProcessorService.cpp');
 const product=read('signal/ProductLogicAutoPressController.h');
 assert.match(req,/generation == signalGeneration[^]+revision == measureFileModeRevision[^]+! measureDisclosureBlocked/);
 assert.match(product,/! request.generation[^]+request.generation != signalUserGeneration\(\)[^]+sameSelection[^]+handleSignalUserAction/);
 assert.match(native,/expectedGeneration != signalUserGeneration\(\)[^]+if \(! signalUserCanStart\(\)/);
});
