import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { test } from 'node:test';

const root = process.env.HN_N1651_ROOT ?? fileURLToPath(new URL('../../../', import.meta.url));
const read = name => readFileSync(`${root}/crates/kirin_measure/src/measure_analysis/${name}`, 'utf8');
const rust = read('sweep_waterfall.rs');
const log = read('log_sweep.rs');
const bands = [...log.match(/pub const FREQ:[^=]+= \[([\s\S]*?)\]/)[1].matchAll(/\d+\.?\d*/g)].map(m=>Number(m[0])).slice(1);
const n = 2048, hop = 256, maxRows = 16, NATIVE_MIN = 4;
const rates=[44100,48000,88200,96000,192000];
const tolerance=10**(-90/20), hann=Array.from({length:n},(_,i)=>.5-.5*Math.cos(2*Math.PI*i/n));
const sum=hann.reduce((a,b)=>a+b), sumSq=hann.reduce((a,b)=>a+b*b,0);
const factor=2**(1/6);
const db = x=>10*Math.log10(x);
const fmt = x=>Number.isFinite(x)?x.toFixed(2):'–';
const regime=(rate)=>Math.floor(.42*(131072-1)/Math.log(.45*rate/10)*Math.log(2));

function fft(x) {
  const re=Float64Array.from(x), im=new Float64Array(n);
  for(let i=1,j=0;i<n;i++){
    let b=n>>1;
    for(;j&b;b>>=1)j^=b;
    j^=b;
    if(i<j)[re[i],re[j]]=[re[j],re[i]];
  }
  for(let m=2;m<=n;m*=2){
    const theta=-2*Math.PI/m, c=Math.cos(theta), s=Math.sin(theta);
    for(let i=0;i<n;i+=m){
      for(let j=0,w=1,v=0;j<m/2;j++){
        const a=i+j,b=a+m/2, tr=re[b]*w-im[b]*v, ti=re[b]*v+im[b]*w;
        re[b]=re[a]-tr; im[b]=im[a]-ti; re[a]+=tr; im[a]+=ti;
        [w,v]=[w*c-v*s,w*s+v*c];
      }
    }
  }
  return {power:j=>re[j]**2+im[j]**2, re, im};
}
function bandDefs(rate) {
  return bands.map(hz=>{
    const lo=Math.max(1,Math.ceil(hz/factor*n/rate));
    const hi=Math.min(n/2,Math.ceil(hz*factor*n/rate));
    return {hz,lo,hi,len:Math.max(0,hi-lo)};
  });
}
function floor(strategy, len, row) {
  const a=(tolerance*sum)**2;
  if(row===0 || strategy==='coherent')return a;
  if(strategy==='bounded-band') return Math.min(a,tolerance**2*sumSq*n*.5/len);
  if(strategy==='white-only') return Math.min(a,8*tolerance**2*sumSq);
  throw new Error('bad model');
}
function noise(seed) {
  let x=seed>>>0;
  return ()=>{ x=(Math.imul(x,1664525)+1013904223)>>>0; return 2*x/2**32-1; };
}
const materials=['silence','noise_-90_dBFS_peak','rt60_0.3s','rt60_2s','resonance_1k'];
function synth(rate, material, seed=8921) {
  const peak=regime(rate), random=noise(seed), a=new Float64Array(2*peak);
  const rt=material==='rt60_0.3s'?.3:material==='rt60_2s'?2:null;
  for(let i=0;i<a.length;i++){
    const t=(i-peak)/rate;
    if(material!=='silence') a[i]=tolerance*random();
    if(material==='direct+bounded-hum') a[i]=.97*tolerance*Math.cos(2*Math.PI*1000*t+seed);
    if(t>0 && rt) a[i]+=.00017*(.8*Math.cos(2*Math.PI*1000*t)+.2*Math.cos(2*Math.PI*1610*t))*10**(-3*t/rt);
    if(t>0 && material==='resonance_1k') a[i]+=.00015*Math.sin(2*Math.PI*1000*t)*10**(-3*t/.9);
  }
  if(!materials.slice(0,2).includes(material))a[peak]+=.65;
  return {a,peak};
}
function obs(a,peak,rate) {
  if(Math.abs(a[peak])<=10*tolerance || !a.every(Number.isFinite))return [];
  const start=peak-n/2;
  if(start<0 || start+n>a.length)return [];
  const steps=Math.floor((a.length-start-n)/hop);
  const rows=Math.min(steps+1,maxRows);
  return rows<NATIVE_MIN?[]:Array.from({length:rows},(_,i)=>{
    const offset=Math.floor(i*steps/(rows-1))*hop, from=start+offset;
    const spectrum=fft(Float64Array.from(hann,(w,z)=>w*a[from+z]));
    return {offset, from, band:bandDefs(rate).map(b=>{
      let total=0;
      for(let k=b.lo;k<b.hi;k++)total+=spectrum.power(k);
      return {...b, mean:b.len?total/b.len:null};
    })};
  });
}
function score(rows,strategy,peak) {
  const reference=Math.max(...(rows[0]?.band ?? []).filter(b=>b.len && b.mean>floor(strategy,b.len,0)).map(b=>b.mean));
  if(!Number.isFinite(reference))return {rows:0,real:0,opportunities:0,depth1k:NaN,last1k:NaN,shown1k:0};
  let depth1k=0,last1k=NaN,real=0,opportunities=0,shown1k=0;
  for(const [i,p] of rows.entries()){
    // A centered FFT can still see the direct impulse when its left edge has not passed it.
    if(p.from<=peak)continue;
    for(const b of p.band){
      if(!b.len)continue;
      opportunities++;
      if(b.mean<=floor(strategy,b.len,i))continue;
      real++;
      if(b.hz===1000) {
        ++shown1k; depth1k=Math.max(depth1k,-db(b.mean/reference)); last1k=i;
      }
    }
  }
  return {rows:rows.length,real,opportunities,depth1k:shown1k?depth1k:NaN,last1k,shown1k};
}
const strategies=['coherent','bounded-band','white-only'];
const matrices = [];
const negatives = [];
for(const rate of rates){
  for(const material of materials){
    const {a,peak}=synth(rate,material); const rows=obs(a,peak,rate);
    matrices.push({rate,material,peak,endMs:(rows.at(-1)?.offset??0)*1000/rate,
      obs:strategies.map(m=>score(rows,m,peak))});
  }
  for(const tag of ['direct+bounded-hum','direct+bounded-noise']){
    let tally=strategies.map(()=>[0,0,0]);
    for(let seed=1;seed<=24;seed++){
      const {a,peak}=synth(rate,tag,seed);
      const rows=obs(a,peak,rate);
      for(const [i,strategy] of strategies.entries()){
        const p=score(rows,strategy,peak);
        tally[i][0]+=p.real; tally[i][1]+=p.opportunities; tally[i][2]+=p.real>0;
      }
    }
    negatives.push({rate,tag,tally});
  }
}

test('5 by 5, raw baseline and finite grid/clock limits',()=>{
  assert.equal(matrices.length,25);
  assert.equal(bands.length,30);
  assert.match(rust,/const N: usize = 2048/);
  assert.match(rust,/min\(ROWS\)/);
  assert.ok(matrices.every(x=>x.obs.every(p=>p.rows<=16)));
  for(const x of matrices){
    assert.equal(x.obs[0].rows,x.obs[1].rows);
    assert.ok(x.obs[0].real<=x.obs[1].real);
  }
});
test('FFT agrees with an independent direct DFT and real half-spectrum Parseval identity',()=>{
  const p=synth(48000,'direct+bounded-hum').a.slice(0,n);
  const a=Array.from(hann,(w,z)=>w*p[z]);
  const f=fft(a);
  for(const k of [1,42,43,44,322,1023]){
    let real=0,im=0;
    for(let i=0;i<n;i++){const x=2*Math.PI*i*k/n;real+=a[i]*Math.cos(x);im-=a[i]*Math.sin(x);}
    assert.ok(Math.abs(f.power(k)-(real*real+im*im))<1e-10);
  }
  const t=a.reduce((acc,x)=>acc+x*x,0)*n;
  const p2=2*Array.from({length:n/2-1},(_,i)=>f.power(i+1)).reduce((a,b)=>a+b)+f.power(0)+f.power(n/2);
  assert.ok(Math.abs(t-p2)<1e-11);
});
test('all silence and standard noise-only positives are refused as sources',()=>{
  for(const x of matrices.filter(q=>materials.slice(0,2).includes(q.material))){
    assert.ok(x.obs.every(o=>o.rows===0));
  }
});
test('240 independent synthetic noise/hum windows sequences: bounded candidate adds no false tail',()=>{
  assert.equal(negatives.length*24,240);
  assert.equal(negatives.reduce((a,b)=>a+b.tally[0][0]+b.tally[1][0],0),0);
  assert.ok(negatives.reduce((a,b)=>a+b.tally[2][0],0)>0,'white-only assumption has a counterexample');
});
test('strong 1k reference still comes from old first-row floor; only observed weak rows recover',()=>{
  const weak=matrices.filter(q=>[48000,96000].includes(q.rate) && !materials.slice(0,2).includes(q.material));
  assert.ok(weak.some(q=>q.obs[1].shown1k>q.obs[0].shown1k));
  assert.equal(floor('bounded-band',9,0),floor('coherent',9,0));
  for(const x of weak){
    assert.ok(x.endMs<300);
    assert.ok(x.obs[1].shown1k<=15);
  }
});
test('exact product source applies only bounded-band floor after first row, strict inequality',()=>{
  assert.ok(/fn band_resolution_power\(/.test(rust),'missing bounded per-band display floor');
  assert.match(rust,/power > row_floor/);
  assert.match(rust,/row == 0/);
  assert.match(rust,/\.min\(bounded \/ bins as f64\)/);
  assert.doesNotMatch(rust,/white_only/);
});
if (process.env.HN_N1651_TABLE==='1'){
  console.log('# WINDOW TABLE rate binHz row0..final-ms 1k-bins floor-extra-dB');
  for(const rate of rates){
    const b=bandDefs(rate).find(x=>x.hz===1000), x=matrices.find(x=>x.rate===rate && x.material===materials.at(-1));
    console.log(['WINDOW',rate,fmt(rate/n),fmt(x.endMs),b.len,fmt(db(floor('coherent',b.len,2)/floor('bounded-band',b.len,2)))].join('\t'));
  }
  console.log('# CASE rate material offset-ms rows base/shown1k/depth1k bounded/... white/...');
  for(const x of matrices)console.log(['CASE',x.rate,x.material,fmt(x.endMs),x.obs[0].rows,
    ...x.obs.map(o=>`${o.real}/${o.shown1k}/${fmt(o.depth1k)}`)].join('\t'));
  console.log('# FALSE rate material each-drawn/opportunities/trials-with-a-false-tail, 24 trials per row');
  for(const p of negatives)console.log(['FALSE',p.rate,p.tag,...p.tally.map(x=>x.join('/'))].join('\t'));
}
