import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const read = p => readFileSync(new URL('../juce_shell/src/'+p,import.meta.url),'utf8');
test('stale/no-window control passes skip identity and retain the existing full check immediately before publishing',()=>{
 const code=read('signal/ProductControllerObserve.h');
 assert.match(code,/mightHaveMeasuredStoppedCadence \(h, stamp\)[^]+clearStoppedCadence\(\)[^]+ScopedTryLock guard\(handleLock\)/);
 assert.match(code,/stamp = hypha::live_compare::callbackWallNanos\(\)[^]+readMeasuredStoppedCadence\(h,stamp,x.blocks[^]+observeStoppedCadence\(x,stamp\)/);
});
test('this change does not create a timer, reserve the output, or lengthen the freshness window',()=>{
 const p=read('signal/MeasuredStoppedCadenceProducerV2.h');
 assert.match(p,/static constexpr std::uint64_t freshnessNs = 100000000/);
 assert.doesNotMatch(p,/startTimer|sleep_for|ScopedLock|new /);
 const q=read('signal/StoppedAuMeasurePolling.h');
 assert.match(q,/if \(prepared\) return 10/);assert.match(q,/idle && ! reaperMonitor \? 250 : 50/);
});
