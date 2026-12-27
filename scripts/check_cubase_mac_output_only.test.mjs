import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import test from 'node:test';
const load=f=>readFileSync(new URL('../juce_shell/src/'+f,import.meta.url),'utf8');
test('macOS device observation is fresh, per process, an explanation rather than admission',()=>{
 const ctrl=load('signal/ProductControllerObserve.h');
 const named=ctrl.slice(ctrl.indexOf('else if (cubaseVst3DeviceBufferNotice'),ctrl.indexOf('else if (sonarDeviceBufferNotice'));
 const observation=ctrl.slice(ctrl.indexOf('bool currentLocalHal'),ctrl.indexOf('else if (cubaseVst3DeviceBufferNotice'));
 assert.match(observation,/currentLocalHal = false;[\s\S]*localFamily = ! separateAu[\s\S]*if \(localFamily\)\s*\{\s*const auto candidate = localMacSignalDiagnostic\.sample \(\s*\{e\.process, h\.prepare, h\.deviceIdentity, h\.wrapper, static_cast<double> \(h\.rate\)\},\s*hypha::live_compare::callbackWallNanos\(\), \[&h\] \{ return readMacDeviceBufferCandidate \(h\); \}\);\s*const auto afterLocalHal = hypha::live_compare::callbackWallNanos\(\);\s*currentLocalHal = currentMacBufferCandidate \(candidate, h\.prepare, afterLocalHal\);\s*admission_diag::observeLocalMacStoppedDevice \(localFamily, currentLocalHal\);/);
 assert.match(named,/#if JUCE_MAC[\s\S]*if \(currentLocalHal\)\s*reason = "BLOCKED CUBASE MAC OUTPUT ONLY";/);
 assert.doesNotMatch(named,/return true|register|publish|\.armed/);
 assert.match(ctrl.slice(ctrl.indexOf('BLOCKED CUBASE MAC OUTPUT ONLY'),ctrl.indexOf('// Re-read the coherent stopped observation')),/return false;/);
 assert.match(load('signal/HostBuffer.cpp'),/kAudioProcessPropertyDevices[\s\S]+check != device/);
 assert.match(load('measure/MeasureLayout.h'),/Cubase processing size and the PRE\/POST pair are unverified/);
});
