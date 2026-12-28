import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import test from 'node:test';
const file = p => readFileSync(new URL('../juce_shell/src/signal/'+p,import.meta.url),'utf8');
const ingress = file('ProductControllerObserve.h');
test('Studio/Sonar/Cubase local geometry is collected in existing Windows admission, not used as I/O configuration',()=>{
 const probe = file('ProductBlockMessage.h');
 assert.match(probe,/windowsStoppedGeometryObserver[\s\S]*?JUCE_WINDOWS[\s\S]*?studioDeviceBufferNotice[\s\S]*?sonarDeviceBufferNotice[\s\S]*?cubaseVst3DeviceBufferNotice/);
 assert.match(ingress,/windowsStoppedGeometryObserver \(2, name\)[\s\S]*?armCubaseGeometryObservation/);
 const arm=ingress.slice(ingress.indexOf('if (! freshConfiguredBuffer'),ingress.indexOf('// Re-read the coherent stopped observation'));
 assert.match(arm,/windowsStoppedGeometryObserver[\s\S]*?readCubaseGeometry[\s\S]*?observeLocalStoppedVst3Geometry/);
 assert.doesNotMatch(arm,/h\.buffer\s*=|admission_diag::reject|registerEndpoint|preparePair|return true/);
 const diag=file('ProductAdmissionDiag.h');
 assert.match(diag,/observeLocalStoppedVst3Geometry\(\)[\s\S]*?localStoppedVst3Geometry = true;/);
 assert.match(file('ProductAdmissionDiag.cpp'),/if \(localStoppedVst3Geometry\) row <<.*local_vst3_geometry=observed/);
 const passive=file('PassiveObservation.h');
 assert.match(passive,/vst3\.processMode == 0/);
});


test("fixed v236: CUBASE-NUENDO normal routing evidence remains distinct", () => {
    { const x=readFileSync(new URL("../juce_shell/src/signal/ProductBlockMessage.h",import.meta.url),"utf8"); for (const s of ["executable.equalsIgnoreCase (\"Cubase\")", "return version.containsOnly (\"0123456789.\")", "BLOCKED CUBASE GEOMETRY ONLY"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/measure/MeasureLayout.h",import.meta.url),"utf8"); for (const s of ["BLOCKED CUBASE DEVICE BUFFER", "BLOCKED CUBASE STOPPED TIMING", "Block size is not the device buffer."]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorHostClock.cpp",import.meta.url),"utf8"); for (const s of ["wrapperType_VST3", "vst3BlockTiming.processMode"]) assert.ok(x.includes(s), s); }
});

test('VST3 playback is reported by realtime and prefetch blocks, a stop is witnessed by realtime only',()=>{
 const patch=readFileSync(new URL('../juce_shell/patches/0020-vst3-native-stop-context.patch',import.meta.url),'utf8');
 assert.match(patch,/data\.processMode == Vst::kRealtime \? 1\s*\n\+\s*: data\.processMode == Vst::kPrefetch \? 2 : 0;/);
 assert.match(patch,/setKirinVst3StopContextPresent \(kirinContext == 1\)/);
 assert.match(patch,/setKirinVst3TransportContextPresent \(kirinContext != 0\)/);
});
