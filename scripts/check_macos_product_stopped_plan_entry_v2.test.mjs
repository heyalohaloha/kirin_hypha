import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import test from 'node:test';
const f=p=>readFileSync(new URL('../juce_shell/src/signal/'+p,import.meta.url),'utf8');
test('Mac exact VST3 peer observations cannot let HAL, a helper, or Logic start new output',()=>{
    const obs=f('ProductControllerObserve.h');
    assert.match(obs,/localFamily = ! separateAu[\s\S]*readMacDeviceBufferCandidate[\s\S]*auto cadenceNow = hypha::live_compare::callbackWallNanos\(\);[\s\S]*h\.wrapper==2 \? observeCadence\(cadenceNow\)[\s\S]*observeStoppedMacPlanEntryV2 \(localFamily, cadenceNow, cadence\.first,cadence\.second\)/);
    assert.match(f("ProductStoppedPlanObservationV2.h"),/familyName == "studio_vst3" \|\| familyName == "cubase_vst3"/);
    assert.match(obs,/localBlindPairBinding\(selected\)[\s\S]*stamp = hypha::live_compare::callbackWallNanos\(\);[\s\S]*readMeasuredStoppedCadence/);
    assert.match(obs,/readMeasuredStoppedCadence\(h,stamp,x\.blocks,&x\.position\)[\s\S]*observeStoppedCadence\(x,stamp\)/);
    assert.match(f('ProductController.cpp'),/ProductStoppedPlanObservationV2\.h/);
    const c=f('ProductStoppedPlanObservationV2.h');
    const guard=c.slice(c.indexOf('void observeStoppedMacPlanEntryV2'),c.length);
    assert.match(guard,/host = sameMacPilotFamily \(family\);[\s\S]*MacPilotInstalledRouteV2 unprovenNative \{\};[\s\S]*reviewMeasuredStoppedPilot \(host, false, \{\}, now, nullptr, \{\}, \{\}, &measuredRoute\)[\s\S]*reviewReceivedStoppedPilot \(host, false, \{\}, now, nullptr, \{\}, &unprovenNative\);/);
    assert.match(f('ProductStoppedPilotReceiveV2.h'),/if \(path\) return chooseStoppedMacPlan \(host,false,\*path,current,now,native,data.ownerCapture,match,data.samples\);/);
    assert.match(guard,/result.lane == StoppedPlanLane::waitForNative\)\s*admission_diag::observeStoppedContentPlan \(selectedPreObserved \? "selected_pre_window_observed_waiting_for_native"\s*: "waiting_for_native"\)/);
    assert.doesNotMatch(guard,/registerEndpoint|startNative|preparePair|h\.buffer\s*=/);
    assert.match(f('ProductStoppedMacPlanEntryV2.h'),/if \(configuredV1\) return.*configuredV1[\s\S]*host == Host::logic[\s\S]*confirmMacPilotOriginV2/);
});
