import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
test('only an observed stopped-VST gap reaches the notice; specialist labels go first',()=>{
 const cpp=read('signal/ProductController.cpp');
 assert.match(cpp,/passiveBlocks.read \(host,[^]+return nullptr;/);
 assert.match(cpp,/stoppedRouteNotice \(why, wrapper, executable\)[^]+wrapperType == wrapperType_VST3 && reason::vst3StoppedTransportNotice \(why\)/);
 const au=read('signal/ProductAuClockReason.h');
 assert.match(au,/return state == State::noRecentCallback \|\| state == State::transport;/);
});
test('existing format, offline, bypass, latency and pairing protections are independent',()=>{
 const passive=read('signal/PassiveObservation.h');
 assert.match(passive,/f.positionValid == 1[^]+f.transport == 1[^]+! f.offline && ! f.bypass/);
 assert.match(read('PluginProcessor.cpp'),/if \(isNonRealtime\(\)\)/);
 assert.match(read('HyphaMeasureLive.h'),/LAYOUT_MISMATCH/);
 assert.match(read('PluginProcessorOutputOwnership.cpp'),/isNonRealtime\(\)/);
});
