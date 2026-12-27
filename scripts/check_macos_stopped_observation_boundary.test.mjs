import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import {test} from 'node:test';
const file=p=>readFileSync(new URL('../juce_shell/src/signal/'+p,import.meta.url),'utf8');
const ctrl=file('ProductControllerObserve.h');
test('per-family Mac receiver observes local HAL but cannot change the timing or product result',()=>{
 const reasons=file('ProductBlockMessage.h');
 assert.match(reasons,/macStoppedObservationFamily[\s\S]*?cubaseVst3DeviceBufferNotice[\s\S]*?studioDeviceBufferNotice[\s\S]*?reaperAuDeviceBufferNotice[\s\S]*?proToolsAaxHostLabel/);
 const before=ctrl.slice(ctrl.indexOf('if (! freshConfiguredBuffer'),ctrl.indexOf('// Re-read the coherent stopped observation'));
 assert.match(before,/! separateAu[\s\S]*?readMacDeviceBufferCandidate[\s\S]*?currentMacBufferCandidate[\s\S]*?observeLocalMacStoppedDevice/);
 assert.doesNotMatch(before,/h\.buffer\s*=|registerEndpoint|preparePair|return true|admission_diag::reject/);
 assert.match(file('ProductAdmissionDiag.cpp'),/if \(localMacFamily\) row <<.*local_hal_family=/);
});
test('no transport/package source or separate AU fallback was admitted',()=>{
 const buffer=file('HostBuffer.cpp');
 assert.match(buffer,/coreAudioDevice \(host, BufferSource::unknown\)/);
 assert.match(buffer,/if \(separateLogicAu\) return \{\}/);
 assert.match(buffer,/name == "Pro Tools"\)[\s\S]*?BufferSource::playbackEngine/);
 const route=file('HostBuffer.h');
 assert.match(route,/e\.source == BufferSource::logicDevice \|\| e\.source == BufferSource::reaper/);
 assert.doesNotMatch(route.slice(route.indexOf('constexpr bool freshConfiguredBuffer'),route.indexOf('struct MacDeviceBufferCandidate')),/BufferSource::unknown/);
 assert.match(ctrl,/if \(separateAu && \(! auVersion \|\| ! hypha::host_identity::measuringAudioUnitHelper \(productHost\.name\)\)\)\s*\{ reason = "BLOCKED AU SEPARATE PROCESS"; return false; \}/);
 assert.equal(ctrl.split('readMacDeviceBufferCandidate (h)').length,2);
});
