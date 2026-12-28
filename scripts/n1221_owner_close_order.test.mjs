import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import {test} from 'node:test';
const read=p=>readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
test('file cancellation boundary and the destruction order preserve active save and close ownership',()=>{
 const ui=read('PluginEditorLifecycle.cpp'), work=read('HyphaMeasureFileWorker.h');
 assert.match(ui,/stopTimer\(\);\s+cancelMeasureResultFile\(\)/);
 // A save the user confirmed is written before the join; the thread leaves only when nothing waits.
 assert.match(work,/~MeasureFileWorker\(\) override\s+\{[^}]*signalThreadShouldExit\(\);\s+notify\(\);\s+stopThread \(-1\)/);
 assert.match(work,/lock_guard<std::mutex> lock \(mutex\);\s+job\.swap \(pending\);(?:\s+\/\/[^\n]*)*\s+if \(! job && threadShouldExit\(\)\) return;\s+\}/);
 assert.match(work,/if \(current\(\) && ! done.destinationIssue\)/);
 assert.match(work,/if \(result.epoch != epoch.load/);
 const processor=read('PluginProcessorLifecycle.cpp');
 assert.match(processor,/invalidateForNativeRelease \(SignalEnd::destroyed\)[\s\S]+postAppPort.reset\(\)[\s\S]+measure_display_owner_destroy/);
});
test('Mac chooses DAW before join but existing child/reader fence remains authoritative',()=>{
 const mac=read('app_compare/PostHelperMacService.cpp');
 assert.match(mac,/quiescePostHelperBeforeJoin\([\s\S]+route.select\(false\)[\s\S]+firstCommand.close\(\)[\s\S]+worker.join\(\)[\s\S]+shutdownOneTurn\(route.readerFenced\(\)\)/);
 assert.match(read('app_compare/PostAppWinProductOwner.h'),/cancel.store \(true\);\s+route.select \(false\);\s+if \(worker.joinable\(\)\) worker.join\(\);/);
});
