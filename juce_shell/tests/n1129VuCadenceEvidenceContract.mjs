import fs from 'node:fs'; import path from 'node:path';
const F = f=>fs.readFileSync(path.join(process.argv[2]||'.',f),'utf8');
let n=0,fail=[]; const check=(name,ok)=>{++n;if(!ok)fail.push(name)};

const a=F('juce_shell/src/HyphaVuFrameCadence.h'),v=F('juce_shell/src/HyphaVuLiveTap.h'),
 w=F('crates/kirin_measure/src/watch_link/fast_vu.rs'),p=F('crates/kirin_measure/src/watch_link/fast_vu_v2_contract.rs');
check('rt-source-not-poll',v.includes('checkpointCount')&&v.includes('for ('));
check('native-scheduler-is-not-pixels',a.includes('probeMs = 8, missingVblankMs = 20')&&a.includes('injectedExtraProbeDelayMs = 4')&&a.includes('not a timer or presentation guarantee'));
check('producer-budget-not-sla',w.includes('TICK: Duration = Duration::from_millis(12)')&&w.includes('TICK: Duration = Duration::from_millis(16)')&&w.includes('75'));
check('v2-true-host-only',p.includes('witness.scope != scope')&&p.includes('"host-presentation"')&&p.includes('presented_frame')&&p.includes('witness.observed_ms, 75')&&p.includes('block.callback_ms, 100'));
const blockMs=(frames,rate)=>1000*frames/rate;
check('negative-v1-raw-end-only',blockMs(2048,48000)>1000/30 && blockMs(4096,48000)>1000/30);
check('v2-density-not-physical-cadence',Math.ceil(32768/49)*1000/44100<1000/30 && blockMs(32768,44100)>100);
function assess(events,{sameClock,capturePixels,input,distinct,observedUntil}){
 if(!sameClock||!capturePixels||!input||!distinct||events.length<2||observedUntil==null)return 'UNKNOWN';
 if(!Number.isFinite(observedUntil)||observedUntil<0)return 'UNKNOWN';
 const first=events[0].pixel;
 // A sample may be in captured pre-roll; no rendered pixel may be outside the observation.
 for(const [i,event] of events.entries()){
  if(!Number.isFinite(event.pixel)||!Number.isFinite(event.sample)
    ||event.pixel<0||event.pixel>observedUntil||event.pixel<event.sample
    ||(i>0&&(event.pixel<=events[i-1].pixel||event.sample<=events[i-1].sample)))return 'UNKNOWN';
 }
 const maxGap=Math.max(first,observedUntil-events.at(-1).pixel,...events.slice(1).map((x,i)=>x.pixel-events[i].pixel));
 const latency=Math.max(...events.map(x=>x.pixel-x.sample));
 return maxGap<=1000/30&&latency<=100?'PASS':'FAIL';
}
const scope={sameClock:true,capturePixels:true,input:true,distinct:true,observedUntil:130};
const fixture=(step,n=4)=>Array.from({length:n},(_,i)=>({sample:i*step,pixel:23+i*step}));
check('positive-synthetic-only',assess(fixture(25,5),scope)==='PASS');
check('print-reuse-not-proof',assess(fixture(25,5),{...scope,distinct:false})==='UNKNOWN');
check('wrong-clock-not-proof',assess(fixture(25,5),{...scope,sameClock:false})==='UNKNOWN');
check('partial-pipeline-not-proof',assess(fixture(25,5),{...scope,capturePixels:false})==='UNKNOWN');
check('lack-visible-refresh',assess(fixture(35),{...scope,observedUntil:130})==='FAIL');
check('late-sound-to-pixel',assess(fixture(25,5).map(x=>({...x,sample:x.sample-81})),scope)==='FAIL');
check('end-gap-not-masked',assess(fixture(25,4),{...scope,observedUntil:140})==='FAIL');
check('pixel-outside-observed-window',assess(fixture(25,5),{...scope,observedUntil:10})==='UNKNOWN');
check('last-pixel-on-observation-end',assess(fixture(25,5),{...scope,observedUntil:123})==='PASS');
check('reversed-pixel-order',assess([{sample:0,pixel:23},{sample:20,pixel:22}],scope)==='UNKNOWN');
check('reversed-sample-order',assess([{sample:11,pixel:23},{sample:5,pixel:45}],scope)==='UNKNOWN');
check('pixel-before-observation',assess([{sample:-2,pixel:-1},{sample:5,pixel:22}],scope)==='UNKNOWN');
check('undefined-observation-end',assess(fixture(25,5),{...scope,observedUntil:NaN})==='UNKNOWN');
check('point-zero-with-finite-observation',assess([{sample:0,pixel:0},{sample:20,pixel:20}],{...scope,observedUntil:40})==='PASS');
console.log(JSON.stringify({n,fail})); process.exitCode = fail.length ? 1 : 0;
