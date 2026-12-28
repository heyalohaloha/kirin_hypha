import assert from "node:assert/strict";
import fs from "node:fs";
import {test} from "node:test";

// Comparison model ONLY. No exported/installable API, no input from raw JSON,
// no DAW commands, no acceptance table and no permission to generate audio.
// 'observed' here denotes a test fixture standing in for a future independently
// authenticated tuple from its own observation lane, not a callback counter.
function reviewFixture(known, blocks) {
  if (known !== "independent observe fixture" || !Array.isArray(blocks) || blocks.length === 0)
    return "missing independent ranges";
  let next=0, lastEach = null, fixed=null, previousOrdinal=-1;
  const used = new Set();
  for(const step of blocks) {
    const {pre, post, a, b} = step;
    const all=[pre,post,a,b];
    if(all.some(x=>!x)) return "missing observation";
    if(pre.role!=="PRE" || post.role!=="POST" || a.role!=="tapA" || b.role!=="tapB")
      return "role mismatch";
    const pair=[pre,post];
    if(pre.worker!==post.worker || !Number.isSafeInteger(pre.worker) || pre.worker<=0)
      return "pair worker not proven";
    if(!Number.isSafeInteger(pre.frames)||pre.frames<=0||pre.frames>4096||
       !Number.isSafeInteger(pre.from)||!Number.isSafeInteger(pre.to)||
       pre.from!==next || pre.to!==next+pre.frames)
      return "pair gap or overlap";
    if(firstScopeInvalid(pre) || (fixed!==null && fixed!==pre.scope) ||
       all.some(x=>x.scope!==pre.scope) || new Set(all.map(x=>x.observer)).size!==4)
      return "scope not proven";
    if(all.some(x=>x.from!==pre.from||x.to!==pre.to||x.frames!==pre.frames||
        x.ordinal!==pre.ordinal||x.lineage!==pre.lineage||x.rate!==pre.rate||!x.observedInThisLane))
      return "same interval not proven";
    if(!Number.isSafeInteger(pre.ordinal)||pre.ordinal!==previousOrdinal+1 ||
        pair.some(x=>!Number.isSafeInteger(x.tick)||x.tick<=0) || pre.tick>=post.tick ||
        post.tick-pre.tick>=100_000_000 ||
        (lastEach!==null && (pre.tick<=lastEach[0] || post.tick<=lastEach[1] ||
           pre.tick-lastEach[0]>=100_000_000 || post.tick-lastEach[1]>=100_000_000)))
      return "pair order not proven";
    if(all.some(x=>typeof x.witness!=="string" || !x.witness || used.has(x.witness)) ||
        new Set(all.map(x=>x.witness)).size!==4)
      return "observation repeated";
    for(const x of all) used.add(x.witness);
    lastEach=[pre.tick,post.tick];
    next=pre.to;previousOrdinal=pre.ordinal;fixed=pre.scope;
  }
  return "matching fixture ranges only";
}
function firstScopeInvalid(x) {
  return typeof x.scope!=="string" || !x.scope || typeof x.lineage!=="string" || !x.lineage ||
    !Number.isSafeInteger(x.rate) || x.rate<8000 || x.rate>384000;
}
function fixture() {
  return Array.from({length:3},(_,i)=>{
    const base={scope:"case one",lineage:"epoch A",from:480*i,to:480*(i+1),ordinal:i,
                frames:480,rate:48000,tick:1_000_000+i*10_000_000,observedInThisLane:true};
    const side=(role,tock,worker)=>({...base,role,observer:role,tick:base.tick+tock,worker,
                                    witness:role+"-"+i});
    return {pre:side("PRE",0,i+1),post:side("POST",20_000,i+1),
            a:side("tapA",10_000,21),b:side("tapB",25_000,57)};
  });
}
const known="independent observe fixture";
test("same-interval next-worker change and independent A/B are comparable only as a fixture",()=>{
  assert.equal(reviewFixture(known,fixture()),"matching fixture ranges only");
  for (const fixtureOnly of ["raw legacy JSON","wall clock","project cursor","callback count"])
    assert.equal(reviewFixture(fixtureOnly,fixture()),"missing independent ranges");
});
test("gap, overlap, reversal, missing, duplicate, wrong scope and unobservable remain not comparable",()=>{
  for(const [mutate,expected] of [
    [x=>x[0].post.worker=19,"pair worker not proven"],
    [x=>x[1].pre.from+=480,"pair gap or overlap"],
    [x=>x[1].pre.from-=480,"pair gap or overlap"],
    [x=>x[1].post.tick=x[1].pre.tick,"pair order not proven"],
    [x=>delete x[1].b,"missing observation"],
    [x=>x[1].a.observedInThisLane=false,"same interval not proven"],
    [x=>x[1].b.from+=480,"same interval not proven"],
    [x=>x[1].b.scope="different project","scope not proven"],
    [x=>x[1].b.observer=x[1].a.observer,"scope not proven"],
    [x=>x[1].b.witness=x[0].b.witness,"observation repeated"],
    [x=>x[1].b.lineage="reloaded","same interval not proven"],
  ]) {
    const f=fixture();mutate(f);assert.equal(reviewFixture(known,f),expected);
  }
});
test("fixed production pair and U07Q require their own untouched physical clocks",()=>{
  const read=p=>fs.readFileSync(new URL("../juce_shell/src/"+p,import.meta.url),"utf8");
  assert.match(read("u07q/Controller.cpp"),/render\[i\] == UINT64_MAX.*valid native clock not supplied/);
  assert.match(read("u07q/Authority.h"),/! nativeClock \(clock, expected\)/);
  // The product pair follows the finished order of PRE and POST; the worker is no longer the proof.
  assert.match(read("signal/ProductRenderClock.h"),/opened != begin \+ b\.frames \|\| ! finished \(false, opened\)/);
  // The review evidence keeps its stricter reading: one worker for every pair turn.
  assert.match(read("signal/ProductRenderClock.h"),/out\.sameWorker = \(tag & 3u\) == 1;/);
});
