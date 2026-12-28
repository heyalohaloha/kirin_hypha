import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
const load=(x)=>readFileSync(new URL('../juce_shell/src/signal/'+x,import.meta.url),'utf8');
test('PRE and selected POST reach the same loaded POST registry as observations only',()=>{
    const ctrl=load('ProductControllerObserve.h');
    assert.match(ctrl,/readMeasuredStoppedCadence\(h,stamp,x.blocks,&x.position\)/);
    assert.match(ctrl,/localBlindPairBinding\(selected\)[\s\S]*observeStoppedCadence\(x,stamp\)/);
    const end=load('ProductEndpoint.cpp');
    assert.match(end,/cadenceRead[\s\S]*cadencePublish/);
    assert.match(end,/dlsym \(module->handle, "kirin_hypha_product_stopped_observe_v2"\)[\s\S]*cadenceOwner.dli_fbase==actual.dli_fbase/);
    assert.match(end,/GetProcAddress\(other,"kirin_hypha_product_stopped_observe_v2"\)/);
    assert.match(load('ProductRegistry.cpp'),/StoppedCadenceRegistryV2 stoppedCadence;/);
    assert.match(load('ProductStoppedCadenceRegistryEntryV2.h'),/std::try_to_lock[\s\S]*book\.find/);
});
test('no start, V1 configured buffer substitution or capture can be created by this receipt',()=>{
    const later=load('ProductStoppedPlanObservationV2.h');
    assert.match(later,/reviewMeasuredStoppedPilot \(host, false, \{\}, now, nullptr, \{\}\)/);
    assert.match(later,/reviewMeasuredStoppedPilot \(host, false, \{\}, now, nullptr, \{\}, \{\}, &measuredRoute\)/);
    assert.doesNotMatch(later,/userAction|requestProductMeasurement|lease\.|capture\s*=/);
    const r=load('ProductRegistry.cpp');
    assert.match(r,/! observed \(id.host\)/);
    assert.match(load('ProductSignalApi.h'),/h\.deviceIdentity[\s\S]*h\.buffer && h\.buffer <= 4096/);
});
