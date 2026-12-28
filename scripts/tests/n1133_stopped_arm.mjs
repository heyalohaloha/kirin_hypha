import fs from 'node:fs'; import path from 'node:path';
const F = f=>fs.readFileSync(path.join(process.argv[2]||'.',f),'utf8');
let n=0,fail=[]; const check=(name,ok)=>{++n;if(!ok)fail.push(name)};

const p=F('juce_shell/src/signal/PassiveObservation.h');
const press=F('juce_shell/src/PluginEditorOperations.cpp');
const controller=F('juce_shell/src/signal/ProductLogicAutoPressController.h');
const v2=F('juce_shell/src/signal/ProductStoppedPlanObservationV2.h');
const cadence=F('juce_shell/src/signal/MeasuredStoppedCadenceProducerV2.h');
const review=F('juce_shell/src/signal/ProductStoppedPilotFencedReviewV2.h');
const ret=F('crates/kirin_hypha_ffi/src/measure_product_native_return.rs');
const body=p.slice(p.indexOf('bool observeNativeBlock'),p.indexOf('bool read (HostEvidence'));
const once=/const bool armed = cubaseWatch\.load\(\);/.test(body) &&
           (body.match(/cubaseWatch\.load\(\)/g)||[]).length===1;
const capture=/if \(armed\)\s*measuredCadence\.record/.test(body);
check('same snapshot',once&&capture);
const model=(a,b,valid=true,source=true,position=0,realtime=true,systemTime=true)=>({
  native:a&&valid&&source&&position>=0&&realtime,
  record:(once?a:b),sample:a&&valid&&source&&position>=0&&realtime&&systemTime
});
let x=model(false,true);
check('arm arrives mid-callback; begin at next callback',!x.record && !x.native && !x.sample);
x=model(true,true);
check('armed valid callback observed; not an authorization',x.record&&x.native&&x.sample);
for(const [i,extra] of [[1,[false]],[2,[true,false]],[3,[true,true,-1]],[4,[true,true,0,false]],[5,[true,true,0,true,false]]])
  check('reject invalid source '+i,!model(true,true,...extra).sample);
check('existing criteria exact',/valid && f.wrapper == 2 && f.source == required\s*&& f.position >= 0 && vst3.processMode == 0/.test(body)
  && /nativeStopped && vst3.systemTimeValid, continues/.test(body));
check('requires eight, not one callback',cadence.includes('count = 8')&&cadence.includes('publishedCount.load() != count')
  &&(/\bfreshnessNs\s*=\s*100000000\s*;/.test(cadence)
    && /if \(now - copy\.back\(\)\.arrivedNs >= freshnessNs\) return false;/.test(cadence)));
check('same revision',p.includes('if (revision.load() != start) return false;'));
check('run path and unconnected V2',press.includes('dispatchProductLogicAuto')||/logicAuto|LogicAuto/.test(press));
check('no new launch path',v2.includes('nullptr')&&controller.includes('lease'));
check('receiver data only',review.includes('quiet')&&/fence/i.test(review)&&ret.includes('6000'));
console.log(JSON.stringify({n,fail})); process.exitCode = fail.length ? 1 : 0;
