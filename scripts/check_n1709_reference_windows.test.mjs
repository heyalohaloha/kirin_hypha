import assert from 'node:assert/strict';
import { test } from 'node:test';
import { readFileSync } from 'node:fs';
const read = p => readFileSync(new URL('../'+p, import.meta.url),'utf8');
const db=x=>10*Math.log10(x);
const energy=x=>10**(x/10);
const average=(...x)=>db(x.map(energy).reduce((a,b)=>a+b,0)/x.length);
const display=x=>Number.isFinite(x)?x.toFixed(1):'—';
test('five idealised differences and rounding at supported rate boundaries',()=>{
 for(const rate of [44100,88200,96000,176400,192000]) {
  const m=Math.round(rate*.4), s=rate*3;
  assert.equal(m/rate,.4);assert.equal(s/rate,3);
  assert.equal(display(average(-20,-26)),'-22.0');
  assert.equal(display(average(-20,-26)-(-26)),'4.0');
  assert.equal(display(average(-20,-40)-(-20)),'-3.0');
  assert.equal(display(db(energy(-20)*m/s)-(-20)),'-8.8');
  assert.equal(display(20*Math.log10(10**(-6/20))),'-6.0');
  assert.equal(display(average(-20,-20,-20,-20,-20,-20,-20,-20,-20,-20)),'-20.0');
  assert.equal(display(NaN),'—');
 }
 assert.match(read('docs/manual/what_it_measures.md'),/illustrative calculations, not measured host results/);
 assert.match(read('docs/manual/what_it_measures.ja.md'),/DAW実測値ではありません/);
});
