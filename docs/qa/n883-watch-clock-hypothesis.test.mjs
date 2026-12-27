import test from 'node:test';
import assert from 'node:assert/strict';
import { MODE, FORMATS, RATES, compare, matrix, predictedStart, selectedOffsets } from './n883-watch-clock-hypothesis.mjs';
const base={rate:48000,frames:8192,format:'VST3',profile:'ideal-one-buffer'};
test('default and explicit off do not nominate points; no model branch writes',()=>{
  for(const row of matrix()){
    assert.equal(row.productionWrites,0);
    if(row.mode===MODE.off) { assert.equal(row.count,0); assert.equal(row.maxDelayMs,null); }
  }
  assert.equal(compare(base).count,0);
});
test('each model can meet the target only under stipulated ideal clocks and non-wire replay',()=>{
  for(const frames of [2048,8192]) for(const format of FORMATS) for(const rate of RATES)
    for(const mode of [MODE.callback,MODE.host]){
      const r=compare({...base,frames,format,rate,mode});
      assert.ok(r.count>=30,r);
      assert.ok(r.maxDelayMs<=100,r);
      assert.equal(r.premature,0);
      const wire=compare({...base,frames,format,rate,mode,shapeGate:true});
      assert.equal(wire.count,0);
    }
});
test('callback recommendation fails the independent 8192/48k cadence/latency combination with a fixed 15ms physical lead',()=>{
  const r=compare({...base,profile:'fixed-15ms',mode:MODE.callback});
  assert.ok(r.count>=30); assert.ok(r.maxDelayMs>100); assert.equal(r.premature,0);
  const small=compare({...base,frames:512,profile:'fixed-15ms',mode:MODE.callback});
  assert.ok(small.premature>0);
});
test('host predictions 20ms too early are not presentations even at an ideal model update rate',()=>{
  for(const format of FORMATS){
    const r=compare({...base,format,profile:'host-early-20ms',mode:MODE.host});
    assert.ok(r.count>=30 && r.premature>0 && r.minDelayMs<0);
  }
});
test('no matching offset from mere wrapper values, no zero reinterpretation, seek and stop deny',()=>{
  for(const format of FORMATS)
    assert.equal(compare({...base,format,profile:'raw-wrapper-only',mode:MODE.host}).count,0);
  assert.equal(compare({...base,revoked:true,mode:MODE.callback}).count,0);
  assert.equal(compare({...base,revoked:true,mode:MODE.host}).count,0);
  const block={instance:'fixture-post',session:'model-session',generation:1,playing:true,first:0,frames:8192,rate:48000,callbackNs:1n,readyNs:2n};
  const host={wrapper:'VST3',valid:true,sameMonotonicEpoch:true,routeBound:true,generation:1,first:0,scheduledFirstNs:5n};
  assert.equal(predictedStart(block,{mode:MODE.host,format:'VST3',binding:block,host}).provenance,'scheduled-estimate-only');
  for(const changed of [{generation:2},{first:1},{valid:false},{routeBound:false},{scheduledFirstNs:0n},{sameMonotonicEpoch:false}])
    assert.equal(predictedStart(block,{mode:MODE.host,format:'VST3',binding:block,host:{...host,...changed}}),null);
  assert.equal(predictedStart(block,{mode:MODE.callback,binding:{...block,session:'other'}}),null);
});
test('first-admission and latest-shape gates can destroy a nominally fast 16384 schedule',()=>{
  for(const mode of [MODE.callback,MODE.host]){
    const shadow=compare({...base,frames:16384,mode});
    assert.ok(shadow.count>=30);
    const gated=compare({...base,frames:16384,mode,shapeGate:true});
    assert.equal(gated.count,0);
    assert.ok(gated.firstAgeRejects>0);
  }
});
test('49 original offsets remain increasing, and end is separate',()=>{
  for(const frames of [512,2048,8192,16384,32768]){
    const {interior,end}=selectedOffsets(frames);
    assert.equal(interior.length,49);
    assert.equal(interior[0],0);
    assert.ok(interior.slice(1).every((v,i)=>v>interior[i]));
    assert.ok(interior.at(-1)<end && end===frames);
  }
});
test('the one-second table has exactly 60 possible ticks, no invented extra point, and rejects invalid shapes',()=>{
  assert.equal(matrix().length,864);
  assert.equal(Math.max(...matrix().map(row=>row.count)),60);
  assert.throws(()=>compare({...base,frames:0}),RangeError);
  assert.throws(()=>compare({...base,rate:1}),RangeError);
});
