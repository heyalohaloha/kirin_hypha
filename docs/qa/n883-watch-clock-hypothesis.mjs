// Test-only shadow model. It has no filesystem, socket, production receipt, wire encoder or sink.
// Clock/host/frame relationships, delays and completion times are injected, never treated as fact.
export const MODE = Object.freeze({ off: 'off', callback: 'callback-plus-one-buffer', host: 'host-schedule-prediction' });
export const FORMATS = ['AU', 'VST3', 'AAX'];
export const RATES = [44100, 48000, 96000];
export const FRAMES = [512, 2048, 8192, 16384];
export const PROFILE = ['ideal-one-buffer', 'fixed-15ms', 'host-early-20ms', 'raw-wrapper-only'];
const SECOND=1_000_000_000n, MS=1_000_000n;
const DISPLAY_HZ=60n, COMMIT_COST=2n*MS, RENDER_COST=3n*MS;
const start=2n*SECOND;
export const framesNs = (f,r) => (BigInt(f)*SECOND)/BigInt(r);
const eligible = n => n === 16384 || n === 32768;
const bindingsEqual = (a,b)=>a.instance===b.instance && a.session===b.session && a.generation===b.generation && a.playing && b.playing;

export function predictedStart(block, request={}) {
  const {mode=MODE.off, format, binding, host}=request;
  if (!binding || !bindingsEqual(binding,block) || block.readyNs<block.callbackNs || block.callbackNs<=0n) return null;
  if (mode===MODE.callback) return {ns:block.callbackNs+framesNs(block.frames,block.rate), provenance:'callback-estimate-only'};
  if (mode !== MODE.host || !host || host.wrapper!==format || !host.valid || !host.sameMonotonicEpoch || !host.routeBound
      || host.generation!==block.generation || host.first!==block.first || typeof host.scheduledFirstNs!=='bigint'
      || host.scheduledFirstNs<block.callbackNs || (format==='AAX' && !host.fictionalPair)) return null;
  return {ns:host.scheduledFirstNs, provenance:'scheduled-estimate-only'};
}

// Choose one most recent attributed checkpoint in its original interval, not a virtual sample.
// The separately measured end is used once, only at the exact end of a predicted block.
export function selectedOffsets(n) {
  return {interior:Array.from({length:49},(_,i)=>Math.floor(i*n/49)), end:n};
}

function fixtures(frames,rate,format,profile) {
  const duration=framesNs(frames,rate);
  const actualLead=profile==='ideal-one-buffer' ? duration : 15n*MS;
  const predicts=profile==='host-early-20ms' ? 90n*MS : 0n;
  const adjustedLead=profile==='host-early-20ms' ? 110n*MS : actualLead;
  const blocks=[];
  for (let id=0; id*frames<rate*4; id++) {
    const first=id*frames, cb=1n+framesNs(first,rate);
    const good={instance:'fixture-post',session:'model-session',generation:1,playing:true};
    const block={...good, id, first, frames, rate, callbackNs:cb, readyNs:cb+RENDER_COST,
                 oracleStartNs:cb+adjustedLead};
    const host=profile==='raw-wrapper-only' && format==='AAX' ? undefined : {
      wrapper:format, valid:true, sameMonotonicEpoch:profile!=='raw-wrapper-only',routeBound:profile!=='raw-wrapper-only',
      first, generation:good.generation, scheduledFirstNs:cb+(profile==='host-early-20ms' ? predicts : adjustedLead),
      fictionalPair:format==='AAX' && profile!=='raw-wrapper-only'
    };
    blocks.push({block,host,good});
  }
  return blocks;
}

const maxNs=(a,b)=>a===undefined || b>a ? b:a;
const minNs=(a,b)=>a===undefined || b<a ? b:a;
const ms = n => typeof n==='bigint'?Number(n)/Number(MS):null;
export function compare({mode=MODE.off,frames,rate,format,profile,shapeGate=false,revoked=false}) {
  if (![...FRAMES,32768].includes(frames) || !RATES.includes(rate) || !FORMATS.includes(format) || !PROFILE.includes(profile))
    throw new RangeError('not a defined injected test shape');
  const facts=fixtures(frames,rate,format,profile);
  const {interior,end}=selectedOffsets(frames);
  let count=0, premature=0, firstAgeRejects=0, lastDue, maxDelay, minDelay, maxGap, lastId, endCount=0;
  let eligibleBlock=-1;
  const hypothetical = facts.map(({block,good,host})=>({
    block,start:predictedStart(block,{mode,format,binding:revoked?{...good,playing:false}:good,host})
  }));
  for (let tick=0n; tick<DISPLAY_HZ; tick++) {
    const at=start+(tick*SECOND)/DISPLAY_HZ;
    const completion=at+COMMIT_COST;
    const current=hypothetical.findLast(({block})=>block.readyNs<=at);
    const allowed=shapeGate ? (current && eligible(frames)?[current]:[]) : hypothetical;
    let picked;
    for (const {block,start:p} of allowed) {
      if (!p || at<block.readyNs || at<p.ns || at>p.ns+framesNs(end,rate)) continue;
      const offset=[...interior,end].findLast(f=>p.ns+framesNs(f,rate)<=at);
      if (offset!==undefined) picked={block,p,offset};
    }
    if (!picked) continue;
    const {block,offset}=picked;
    if (shapeGate && eligibleBlock!==block.id && completion-block.callbackNs>100n*MS) {
      firstAgeRejects++;
      continue;
    }
    eligibleBlock=block.id;
    // End and next start at the same absolute frame are not two distinct observations.
    const absolute=block.first+offset;
    if (lastDue!==undefined && absolute<=lastDue) continue;
    lastDue=absolute; count++; endCount+=offset===end?1:0;
    const signed=completion-block.oracleStartNs-framesNs(offset,rate);
    premature+=signed<0n?1:0;
    maxDelay=maxNs(maxDelay,signed);
    minDelay=minNs(minDelay,signed);
    if (lastId!==undefined) maxGap=maxNs(maxGap,completion-lastId);
    lastId=completion;
  }
  return {count,premature,maxDelayMs:ms(maxDelay),minDelayMs:ms(minDelay),maxGapMs:ms(maxGap),endCount,firstAgeRejects,
      productionWrites:0, reason:eligible(frames)?'no independent presentation observation':'wire frame size is ineligible'};
}

export function matrix(){
  const all=[];
  for(const format of FORMATS) for(const rate of RATES) for(const frames of FRAMES)
    for(const profile of PROFILE) for(const mode of Object.values(MODE))
      for(const shapeGate of [false,true]){
        const sample={mode,format,rate,frames,profile,shapeGate};
        all.push({...sample,...compare(sample)});
      }
  return all;
}
