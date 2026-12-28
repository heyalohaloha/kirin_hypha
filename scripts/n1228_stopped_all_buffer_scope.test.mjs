import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../juce_shell/src/signal/'+p,import.meta.url),'utf8');
test('the stopped buffer book checks the owner first, still revokes on its own preparation/rate',()=>{
 const code=read('ConfirmedDeviceBuffer.h');
 assert.match(code,/r\.pid != pid[^]+r\.rate != rate[^]+withdraw\(\)[^]+sides\[i\]\.prepare != r\.prepare[^]+withdraw\(\)/);
});
test('control-only book and cadence reads do not need a new RT writer or wait',()=>{
 const out=read('ProductConfirmedBufferEntryV1.h'), cadence=read('ProductStoppedCadenceRegistryEntryV2.h');
 assert.match(out,/try_to_lock/);assert.match(cadence,/try_to_lock/);
 assert.match(read('ProductConfirmedBufferController.h'),/if \(! messageThread\(\)/);
});
