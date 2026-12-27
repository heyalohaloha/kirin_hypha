import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const read=p=>readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
test('an accepted first press owns a context and rejects stale AUTO arrival, including sealing',()=>{
 const start=read('signal/ProductLogicAutoPressController.h'),control=read('signal/ProductController.cpp');
 assert.match(start,/if \(! received\) return false;[^]+if \(request.automatic && first && contextSurvived && presentationRun\)[^]+autoResultStartContext = startContext/);
 assert.match(control,/if \(autoResultContextCurrent\(\) && hypha::signal_product::isCurrentAutoPoint[^]+point.plan == request.plan && point.generation == request.pair/);
 assert.match(control,/autoInterrupted && autoResultContextCurrent\(\)/);
});
test('reopening rechecks and empties stale results with a new revision; saving rechecks the same owner',()=>{
 const view=read('signal/ProductLogicAutoPressController.h'), files=read('PluginProcessorService.cpp');
 assert.match(view,/autoResultContextCurrent \(true\)\) return false;[^]+productSnapshot.automatic = \{\};[^]+revision = \+\+productSnapshotRevision/);
 assert.match(view,/expireAutoResultContext\(\);[^]+copyForView \(automatic, signal\)/);
 assert.match(files,/mode == 0u && \(! autoResultContextCurrent \(true\)[^]+kirin_hypha_auto_matches/);
 assert.match(files,/presentation == 0 \|\| measureFilePresentation\(\) != presentation/);
});
