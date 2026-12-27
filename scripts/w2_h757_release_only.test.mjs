import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const read=p=>fs.readFileSync(new URL('../'+p,import.meta.url),'utf8');
// Whitespace is formatter-owned; the shared statements live in included files.
const flat=(...p)=>p.map(read).join('\n').replace(/\s+/g,' ').replace(/ \./g,'.');
const release=flat('crates/kirin_hypha_ffi/src/measure_signal_post_release_only.rs');
const rust=flat('crates/kirin_hypha_ffi/src/measure_signal_rt_post.rs');
const ffi=flat('crates/kirin_hypha_ffi/src/measure_signal_rt_ffi.rs','crates/kirin_hypha_ffi/src/measure_signal_rt_release_ffi.rs');
const control=flat('crates/kirin_hypha_ffi/src/measure_signal_post_stop_control.rs');
const trial=flat('crates/kirin_hypha_ffi/src/measure_signal_rt_trial.rs');
const hold=flat(...['hold','hold_ffi','guard','track','press'].map(n=>`crates/kirin_hypha_ffi/src/measure_signal_post_${n}.rs`));
const native=read('juce_shell/src/HyphaSignalNativeCallback.h')+read('juce_shell/src/HyphaSignalNativeRelease.h');
const pair=read('juce_shell/src/signal/ProductPair.h')+read('juce_shell/src/signal/ProductPairService.h');
const endpoint=read('juce_shell/src/signal/ProductEndpoint.h');
const baseHasReleaseOnly=ffi.includes('kirin_hypha_signal_post_rt_release_only');
const route=(proof,playing,sequence,manual=false)=>{
 let elapsed=0n,rem=0n,rateOld=0n,muted=true,thresholdBlock=null,firstPass=null;
 for(let i=0;i<sequence.length;i++){
  const {frames,rate,valid}=sequence[i];
  if(!muted){firstPass=i;break}
  if(!baseHasReleaseOnly&&!valid)continue;
  if(manual&&i===1){muted=false;firstPass=i;break}
  if(proof&&playing){
   const r=BigInt(rate);if(rateOld!==r){rem=0n;rateOld=r}
   const n=BigInt(frames)*1000000000n+rem;elapsed+=n/r;rem=n%r;
   if(elapsed>=4000000000n){thresholdBlock=i;muted=false;}
  }
 }
 return{thresholdBlock,firstPass,elapsed};
};
const scenarios={
 oversized:Array.from({length:100},()=>({frames:4097,rate:48000,valid:false})),
 channels3:Array.from({length:800},()=>({frames:480,rate:48000,valid:false})),
 rateChange:[...Array.from({length:200},()=>({frames:480,rate:48000,valid:false})),...Array.from({length:600},()=>({frames:960,rate:96000,valid:false}))],
 alternating:Array.from({length:800},(_,i)=>({frames:480,rate:48000,valid:i%2===0}))
};
for(const [shape,blocks] of Object.entries(scenarios)) for(const proof of [true,false]) for(const playing of [true,false]) {
 test(shape+' proof='+proof+' playing='+playing,()=>{
  assert(baseHasReleaseOnly,'source lacks a release-only entry for invalid shape');
  const r=route(proof,playing,blocks);
  if(proof&&playing){assert(r.thresholdBlock!==null);assert(r.firstPass===r.thresholdBlock+1);assert(r.elapsed>=4000000000n);}
  else assert.equal(r.firstPass,null);
  const manual=route(proof,playing,blocks,true);assert.equal(manual.firstPass,1);
 });
}
test('Rust release-only reads no PCM, never starts capture, preserves proof and revocation',()=>{
 const block=release.slice(release.indexOf('pub(super) fn post_release_only('));
 assert.match(block,/command.mute_relay.record_post\(command.binding, None\)/);
 assert.match(block,/command.ingress.cancel\(\)/);
 // It has no clock of its own: only the endpoint's hold ends it.
 assert.doesNotMatch(block,/transport|rate:|since_stop/);
 assert.match(block,/pub\(super\) fn end_post\([\s\S]*command.ingress.cancel\(\)[\s\S]*command.mute.release_now\(/);
 assert.doesNotMatch(block,/block\.input|observe_native_muted_callback|\.begin_qualified\(/);
 assert.doesNotMatch(rust,/since_stop|ReleaseClock|user_release_due/);
 assert.match(control,/owner_revoked \|\| self.pre_has_stopped\(\)/);
 assert.match(trial,/may_release\(self.stopped\)/);
});
test('C++ earliest invalid paths progress owner and hold with no output pointers',()=>{
 assert.match(native,/advanceReleaseOnly \(command, static_cast<std::uint32_t> \(std::max \(0, frames\)\)\)/);
 assert.match(pair,/if \(! a \|\| ! f.frames \|\| f.frames > 4096[\s\S]*releaseWithoutAudio \(f.frames\)/);
 assert.match(pair,/if \(post && f.released\) sides\[1\].endPostCommand\(\);\s*if \(! a \|\| ! f.frames/);
 assert.equal(endpoint.match(/f.released = kirin_hypha_post_hold_starts_block \(hold.get\(\), (?:f\.tick|now), transport == 2, (?:f\.)?frames, lease\.action, lease\.run\)/g)?.length,2);
 assert.match(endpoint,/f.channels = 0[\s\S]*process64 \(&p.lease, &f, nullptr, nullptr\)/);
 // A loud input is a loud one in every shape, and none at all is never a quiet one.
 assert.match(endpoint,/if \(pcm.getNumChannels\(\) < 1 \|\| pcm.getNumSamples\(\) <= 0\)\s*return std::numeric_limits<float>::quiet_NaN\(\)/);
 assert.equal(endpoint.match(/holdOutput \(result, lease[\s\S]{0,80}?(inputPeak \(pcm\)|, peak)\)/g)?.length,2);
 assert.match(hold,/let heard = !matches!\(block.peak.partial_cmp\(&quiet\), Some\(Less\)\)/);
 assert.match(hold,/if heard && !block.playing && !block.muted && self.left\(\) < SECOND/);
});
test('normal and invalid POST paths share 20ms cosine, no allocation, no stale fade on mute',()=>{
 const f=read('juce_shell/src/HyphaPostReturnFade.h');
 assert.match(f,/remaining = 0.02/);
 assert.match(f,/0.5 - 0.5 \* std::cos/);
 assert.match(f,/remaining -= step/);
 assert.doesNotMatch(f,/new |malloc|mutex|lock_guard|sleep|wait/);
 assert.match(endpoint,/returnFade.muted\(\); pcm.clear\(\)/);
 assert.match(endpoint,/finishOutput \(pcm, cleared, rate\)/);
 assert.match(native,/finalOutputOwner/);
 assert.match(pair,/false\); \/\/ endpoint owns final fade/);
});
test('bypass release proof does not re-publish ordinary meter or ingress',()=>{
 const proc=read('juce_shell/src/ProcessorAudioCallback.h');
 const block=proc.slice(proc.indexOf('::processSignalReleaseOnly ('),proc.indexOf('::processSignalReleaseOnly<double>'));
 assert.match(block,/getPlayHead\(\)[\s\S]+getPosition\(\)[\s\S]+getKirinVst3TransportContextPresent/);
 assert.doesNotMatch(block,/readHostProcessClock|hostProcessHeartbeat|hostClockProbe|kirin_hypha_note_post_transport/);
 assert.match(block,/if \(offline\)[\s\S]+return false;[\s\S]+getPlayHead\(\)/);
 assert.match(read('juce_shell/src/PluginProcessor.cpp'),/return processSignalReleaseOnly \(buffer, SignalEnd::passiveRecordOrBypass, false\)/);
});
test('project replacement revokes before restore, release-only does not reopen a capture',()=>{
 assert.match(read('juce_shell/src/PluginProcessorState.cpp'),/invalidateForNativeRelease \(SignalEnd::stateRestored\)[\s\S]+authority.restoringState/);
 assert.match(native,/command.lifetime->detach \(EndCause::blockShape\)[\s\S]+if \(! command.postFence.load/);
 assert.match(hold,/std::array::from_fn\(\|i\| \{\s*let word = self\.unfinished\(i, &outputs\.alive\);[\s\S]*?AtomicU64::new\(word\.map_or\(0, Word::serial\)\)/); // a later POST inherits, an earlier one does not
 assert.match(hold,/Stage::Play if block.playing && !news => self.rest.count\(block\)/); // no proof, no count
});
test('release callback heartbeat never becomes fresh measurement or quiet observation',()=>{
 assert.match(endpoint,/lastReleaseCallbackAt.store \(f.tick, std::memory_order_relaxed\)/);
 const start=endpoint.indexOf('bool withoutUsableNativePath');const end=endpoint.indexOf('void finishPre',start);const block=endpoint.slice(start,end);
 assert.doesNotMatch(block,/observeNativeBlock|observeInput|getReadPointer/); // its peak goes to the hold only
 assert.match(endpoint,/! releaseCallback && passiveBlocks.silent/);
});
test('protective delay counts nanoseconds across rate changes with no quiet data',()=>{
 assert.match(hold,/u64::from\(block.frames\) \* SECOND \+ carry/);assert.match(hold,/carry = carry \* rate \/ before/);
 assert.match(hold,/if rate == 0 \{ 384_000 \} else \{ rate \}/);assert.match(hold,/self.left\(\) < SECOND \{ self.start\(SECOND\)/);
 for(const rate of [8000n,11025n,22050n,32000n,44100n,48000n,88200n,96000n,176400n,192000n,352800n,384000n])assert.equal(56448000n%rate,0n);
 const duration=48000n*1000000000n/48000n;
 assert.equal(duration-24000n*1000000000n/48000n-48000n*1000000000n/96000n,0n);
});
test('a 20ms raised cosine remains monotone, bounded and cross-rate continuous',()=>{
 const f=read('juce_shell/src/HyphaPostReturnFade.h');assert.match(f,/0\.5 - 0\.5 \* std::cos/);
 let rem=.02;const samples=[];for(const [rate,n] of [[48000,480],[96000,960],[96000,1]])for(let i=0;i<n;i++){
   samples.push(rem<=1e-12?1:.5-.5*Math.cos(Math.PI*(.02-rem)/.02));rem=Math.max(0,rem-1/rate);
 }
 assert.equal(samples[0],0);assert(Math.abs(samples[480]-.5)<1e-12);assert.equal(samples.at(-1),1);
 assert(samples.every((v,i)=>v>=0&&v<=1&&(!i||v>=samples[i-1])));
 assert(Math.max(...samples.slice(1).map((x,i)=>x-samples[i]))<.00164);
});
test('notice and both manuals distinguish proof playback from manual restore',()=>{
 const ui=read('juce_shell/src/HyphaSignalMuteNotice.h');const ja=read('juce_shell/src/HyphaJapaneseMeasureStops.cpp');
 assert.match(ui,/playRestores\(\) \? "POST is muted: play for 4 s/);
 assert.match(ui,/over 20 ms/);assert.match(ui,/Output restored\. To measure, press Start again\./);assert.match(ja,/POSTの消音を続けています/);assert.match(ja,/4秒再生すると戻ります/);
 assert.match(read('docs/manual/measure_stopped.md'),/playing alone does not restore the output/);
 assert.match(read('docs/manual/measure_stopped.ja.md'),/PREが止まったと確かめられない時は、再生だけでは戻りません/);
});
test('retired owner cannot skip the remaining fade in an invalid double or qualification callback',()=>{
 const d=read('juce_shell/src/PluginProcessorPrecision.cpp');
 const proc=read('juce_shell/src/ProcessorAudioCallback.h');
 assert.match(d,/if \(unavailable\(\)\) \/\/ includes a continuing return fade/);
 assert.match(proc,/! signalMeasureCallback.hasPrepared\(\) && ! signalMeasureCallback.hasReturnFadeOnAudioThread\(\)/);
});

test('when four seconds of playing opens everything, the mute notice names only playing', () => {
 assert.match(read('juce_shell/src/HyphaSignalMuteNotice.h'), /playRestores\(\) \? "POST is muted: play for 4 s to restore"/);
 assert.match(read('juce_shell/src/HyphaJapaneseMeasureStops.cpp'), /u8"POSTを消音中：4秒再生すると戻ります" \}/);
});
test('without that proof the mute notice names only the press, and the press says it is returning', () => {
 assert.match(read('juce_shell/src/HyphaSignalMuteNotice.h'), /: "POST is muted \(press to restore now\)"\);/);
 // The notice itself and MENU answer a press with the same words.
 assert.match(read('juce_shell/src/HyphaSignalMuteNotice.h'), /return pressed \? returningText : why;/);
 assert.match(read('juce_shell/src/HyphaSignalMuteNotice.h'), /returningText = "Returning to normal output";/);
 assert.match(read('juce_shell/src/PluginEditorOperations.cpp'), /signalMuteNotice\w*(?:\.|->)answer \(/);
});
