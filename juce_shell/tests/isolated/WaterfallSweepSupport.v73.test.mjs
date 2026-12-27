import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {test} from 'node:test';
const dir=process.env.HN_N1651_SUPPORT_SOURCE??new URL('../../../',import.meta.url);
const read = f=>readFileSync(new URL('crates/kirin_measure/src/'+f,dir),'utf8');
const signal=read('measure_probe_signal.rs'), sweep=read('measure_analysis/log_sweep.rs');
const fall=read('measure_analysis/sweep_waterfall.rs'), offline=read('measure_offline/decay.rs');
const rateFraction=Number(signal.match(/RESPONSE_SWEEP_RATE_FRACTION: f64 = ([\d.]+)/)[1]);
const n=2048, factor=2**(1/6), window=Array.from({length:n},(_,i)=>.5-.5*Math.cos(2*Math.PI*i/n));
function power(rate, center, sourceHz) {
  const lo=Math.ceil(center/factor*n/rate), hi=Math.min(n/2,Math.ceil(center*factor*n/rate));
  if(hi<=lo)return null;
  let total=0;
  for(let k=Math.max(1,lo);k<hi;k++){
    let r=0,i=0;
    for(let j=0;j<n;j++){
      const a=-2*Math.PI*k*j/n, x=window[j]*.001*Math.cos(2*Math.PI*sourceHz*j/rate);
      r+=x*Math.cos(a); i+=x*Math.sin(a);
    }
    total+=r*r+i*i;
  }
  return total/(hi-lo);
}
const bandSupported = (rate,center) => center*factor < rate*rateFraction*.96;
const includeFull = (rate, center, hi) => bandSupported(rate,center) && hi>0;
const rates=[44_100,48_000,88_200,96_000,192_000];
const tol=10**(-90/20), legacy=(tol*window.reduce((a,b)=>a+b,0))**2;

test('existing Sweep definition and DECAY use explicit passband instead of Nyquist',()=>{
  assert.match(sweep,/let limit = fs \* RESPONSE_SWEEP_RATE_FRACTION/);
  assert.match(sweep,/if f <= f0 \|\| f >= limit/);
  assert.match(sweep,/\(limit - f\) \/ \(0.04 \* limit\)/);
  assert.match(offline,/upper >= limit \* 0.96/);
});
test('positive legacy FFT at unsupported complete-band edge does not prove that edge was excited',()=>{
  for (const rate of rates.slice(0,2)) {
    const measured=rate===44100?19100:20200;
    assert.ok(measured<rate*rateFraction);
    assert.ok(power(rate,20000,measured)>legacy);
    assert.equal(bandSupported(rate,20000),false);
    assert.equal(bandSupported(rate,16000),true);
    assert.ok(power(rate,16000,16000)>legacy);
  }
});
test('same 20k supported at higher rates and real in-band point stays an ordinary result',()=>{
  for (const rate of rates.slice(2)) {
    assert.equal(bandSupported(rate,20000),true);
    assert.ok(power(rate,20000,20000)>legacy);
  }
  assert.equal(includeFull(192000,20,0),false,'no FFT bin stays unobserved');
});
test('cutoff applies before band mean and before using any point as a reference',()=>{
  assert.ok(fall.includes('settled_upper_hz'), 'missing passband bound');
  assert.match(fall,/let settled_upper_hz = rate \* super::RESPONSE_SWEEP_RATE_FRACTION \* 0.96;/);
  assert.match(fall,/if hz \* factor >= settled_upper_hz \{\s*return \(hz, 0, 0\);/);
  assert.match(fall,/if hi <= lo \{\s*return None;/);
  assert.match(fall,/if row == 0 \{\s*reference = powers.iter\(\).flatten\(\)/);
});
