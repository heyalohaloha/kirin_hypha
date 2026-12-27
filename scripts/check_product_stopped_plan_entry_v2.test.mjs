import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import test from 'node:test';
const f=p=>readFileSync(new URL('../juce_shell/src/signal/'+p,import.meta.url),'utf8');
test('both Windows paths enter the guarded state with selected-peer observation only; missing real native grant cannot start',()=>{
    const obs=f('ProductControllerObserve.h');
    assert.match(obs,/observeStoppedPlanEntryV2 \(controller_plan::StoppedPilotHost::cubaseWin, cadenceNow, cadence\.first,cadence\.second\)/);
    assert.match(obs,/sonarWin : controller_plan::StoppedPilotHost::studioWin[\s\S]*observeStoppedPlanEntryV2 \(variant, cadenceNow, cadence\.first,cadence\.second\)/);
    assert.match(obs,/localBlindPairBinding\(selected\)[\s\S]*stamp = hypha::live_compare::callbackWallNanos\(\);[\s\S]*readMeasuredStoppedCadence/);
    assert.match(obs,/readMeasuredStoppedCadence\(h,stamp,x\.blocks,&x\.position\)[\s\S]*observeStoppedCadence\(x,stamp\)/);
    assert.match(f('ProductController.cpp'),/ProductStoppedPlanObservationV2\.h/);
    const c=f('ProductStoppedPlanObservationV2.h');
    const guard=c.slice(c.indexOf('void observeStoppedPlanEntryV2'),c.indexOf('#endif'));
    assert.match(guard,/reviewMeasuredStoppedPilot \(host, false, \{\}, now, nullptr, \{\}\);[\s\S]*if \(result.lane == StoppedPlanLane::waitForNative\)\s*admission_diag::observeStoppedContentPlan \(selectedPreObserved \? "selected_pre_window_observed_waiting_for_native"\s*: "waiting_for_native"\)/);
    assert.match(f('ProductStoppedPilotReceiveV2.h'),/return chooseStoppedPlan \(host,false,current,now,native,data.ownerCapture,match,data.samples\);/);
    assert.match(f('ProductStoppedPlanEntryV2.h'),/if \(! native \|\| [^;]*\)\s*return \{Lane::waitForNative,\{\}\};/);
    assert.doesNotMatch(guard,/registerEndpoint|startNative|preparePair|h\.buffer\s*=/);
    assert.match(f('ProductControllerPlan.cpp'),/sameConfiguredPlan \(plan.buffer, host.buffer\)/);
});
