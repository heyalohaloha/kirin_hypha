import {readSplitSource} from './h830/read_split_source.mjs';
import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
const base=path.resolve(path.dirname(fileURLToPath(import.meta.url)),'..');
const root=process.env.H761_SOURCE || base;
const read=p=>readSplitSource(path.join(root,p),'utf8');
const src=n=>read('juce_shell/src/'+n);
const ffi=()=>read('crates/kirin_hypha_ffi/src/lib.rs');
test('old ABI stays available; new ABI has exact four states and no output on busy',()=>{
 const h=read('crates/kirin_hypha_ffi/include/kirin_hypha_ffi.h');
 assert.match(h,/bool kirin_hypha_poll_analysis_owners\(/);
 assert.match(h,/uint8_t kirin_hypha_poll_analysis_owners_typed\(/);
 for(const [i,key] of ['READY','BUSY','MISSING','WRONG_SHAPE'].entries())
  assert.match(h,new RegExp('KIRIN_PRESENTATION_'+key+' '+i+'u'));
 const typed=ffi().split('fn kirin_hypha_poll_analysis_owners_typed(')[1].split('/// Read optional')[0];
 assert.equal((typed.match(/try_analysis_slot_owners\(/g)||[]).length,1);
 assert.match(typed,/out_size as usize != std::mem::size_of/);
 assert.match(typed,/else \{\s*return BUSY;/);
 assert.match(typed,/\*out = to_c_analysis_owners\(names, occupied\)/);
 assert.ok(typed.indexOf('return BUSY;')<typed.indexOf('*out ='));
});
test('UI processor bridge only tries once; source identity needs triple and valid formatting',()=>{
 const p=src('PluginProcessorAnalysis.cpp');
 const bridge=p.split('::pollAnalysisSlotLabelTyped (')[1].split('hypha::metric_needle')[0];
 assert.equal((bridge.match(/ScopedTryLock/g)||[]).length,1);
 assert.doesNotMatch(bridge,/ScopedLock/);
 assert.match(bridge,/if \(!lock.isLocked\(\)\) return Status::busy/);
 assert.match(bridge,/hyphaHandle == nullptr \|\| measurementFormatHeld\(\)/);
 const stamp=p.split('::analysisPresentationSource()')[1].split('::pollAnalysisSlotLabelTyped')[0];
 assert.match(stamp,/restoreOrPairTicket\(\)/);assert.match(stamp,/watchViewEngineGeneration\(\)/);
 assert.match(stamp,/analysisApplication.presentationGeneration\(\)/);
 assert.doesNotMatch(stamp,/ScopedLock|ScopedTryLock/);
 const state=src('HyphaAnalysisDemand.h');
 assert.equal((state.match(/presentationEngine.store \(0,/g)||[]).length,2);
 assert.match(state,/presentationEngine.store \(ready \? engineGeneration : 0,/);
});
test('only current or original-timestamp bounded UI values; lifecycle and stop clear',()=>{
 const gate=src('HyphaAnalysisPresentationGate.h');
 assert.match(gate,/authority == other.authority && format == other.format && engine == other.engine/);
 assert.match(gate,/if \(!active\)\s*\{\s*clear\(\);/);
 assert.match(gate,/if \(status == Status::ready\)\s*\{\s*accepted = source; observedAt = now/);
 assert.equal((gate.match(/observedAt = now/g)||[]).length,1);
 assert.match(gate,/now - observedAt < 1000.0/);
 assert.match(gate,/status != Status::busy/);
 const editor=src('PluginEditorAnalysis.cpp'), drum=src('PluginEditorDrumSnapshots.cpp');
 assert.match(editor,/before.same \(after\)/);
 assert.match(editor,/analysisOwnerLabel\.observe/);
 assert.match(editor,/const auto ownerNames = refreshAnalysisOwnerLabel \(liveInput\)/);
 assert.match(drum,/const auto owners = refreshAnalysisOwnerLabel \(liveInput\)/);
 assert.doesNotMatch(editor,/processorRef\.pollAnalysisSlotLabel \(/);
 assert.doesNotMatch(drum,/processorRef\.pollAnalysisSlotLabel \(/);
 assert.match(src('PluginEditorMeterActions.cpp'),/clearAnalysisOwnerLabel\(\);/);
 assert.match(src('PluginEditorNavigation.cpp'),/clearAnalysisOwnerLabel\(\);/);
});
test('five analysis line readers get separate typed status with bounded UI-only hold',()=>{
 const editor=src('PluginEditorAnalysis.cpp');
 for(const method of ['Psb','MidSideSpectrum','SpectrumBatch','AbsoluteBatch','PerceptualBatch'])
  assert.match(editor,new RegExp('poll'+method+'Typed'));
 for(const i of [0,1,2,3,4]) assert.match(editor,new RegExp('analysisLineDecision \\('+i+','));
 assert.match(editor,/demand != analysisLineDemand/);
 assert.match(editor,/if \(watchWindowId != 0 && freshForWatch\)/);
 assert.equal((editor.match(/status != Status::busy && sameSource\(\)/g)||[]).length,3);
 assert.match(src('PluginEditorCapture.cpp'),/externalAnalysisBodyShowing\(\) && \(analysisOwnerReadBusy \|\| analysisLineReadBusy/);
 const h=src('PluginProcessorAnalysis.cpp');
 for(const method of ['Psb','MidSideSpectrum','SpectrumBatch','AbsoluteBatch','PerceptualBatch']){
  const text=h.split('::poll'+method+'Typed (')[1].split('\n}\n')[0];
  assert.equal((text.match(/ScopedTryLock/g)||[]).length,1);
  assert.doesNotMatch(text,/ScopedLock/);
  assert.match(text,/return ReadStatus::busy/);
 }
 const f=read('crates/kirin_hypha_ffi/src/spectrum_view_abi.rs').split('fn kirin_hypha_poll_spectrum_batch_typed(')[1].split('const FOCUS_TRAIL_CAPACITY')[0];
 assert.equal((f.match(/engine\.poll_spectrum_batch\(/g)||[]).length,1);
 assert.match(f,/return 1;/);
 assert.ok(f.indexOf('return 1;')<f.indexOf('*out = batch'));
});
test('ATTACK busy is display-only; three entries distinguish missing and shape, capture guarded',()=>{
 const h=src('HyphaSnapshotSource.cpp');const editor=src('PluginEditorDrumSnapshots.cpp');
 for(const name of ['navigationPresentation','summaryPresentation','singlePresentation']){
  const s=h.split('Source::'+name+' (')[1].split('\n}\n')[0];
  assert.equal((s.match(/ScopedTryLock/g)||[]).length,1);
  assert.match(s,/!lock.isLocked\(\).*KIRIN_SNAPSHOT_BUSY/);
  assert.match(s,/hyphaHandle == nullptr.*KIRIN_SNAPSHOT_RETIRED/);
  assert.match(editor,new RegExp('source\\.'+name));
 }
 assert.match(editor,/attackReadGates/);
 assert.match(editor,/attackView\.setPresentationBusyHidden/);
 const component=src('HyphaAttackV2Component.cpp').split('void AttackComponent::setPresentationBusyHidden')[1].split('void AttackComponent::retireV2')[0];
 assert.doesNotMatch(component,/retire|cancel|requestSingle/);
});
test('SOUND preserves existing UI packet on actual busy, never leaves old save enabled',()=>{
 const f=read('crates/kirin_hypha_ffi/src/time_measure_sound_ffi.rs');
 assert.match(f,/fn read_presentation\(/);
 assert.match(f,/TryLockError::WouldBlock => \(UNAVAILABLE, 1\)/);
 const typed=f.split('fn kirin_hypha_poll_measure_sound_result_typed(')[1];
 assert.match(typed,/Err\(\(state, status\)\)/);
 assert.match(typed,/if status == 0 \{\s*unsafe \{ state_out.write\(state\) \};\s*\}/);
 const p=src('PluginProcessorService.cpp').split('::pollMeasureSoundTyped (')[1].split('::measureAbResponseToken')[0];
 // The pair lock comes first, as in pairWaitSnapshot; either one held elsewhere is busy, never a wait.
 assert.equal((p.match(/ScopedTryLock/g)||[]).length,2);
 assert.equal((p.match(/ScopedLock/g)||[]).length,0);
 assert.match(p,/ScopedTryLock pairLock \(automaticPair\.lock\)[\s\S]*ScopedTryLock lock \(handleLock\);/);
 assert.match(p,/! pairLock\.isLocked\(\) \|\| ! lock\.isLocked\(\)\) return Status::busy;/);
 const e=src('PluginEditorLifecycle.cpp');
 assert.match(e,/soundPresentationGate\.observe/);
 assert.match(e,/setMeasureFilePresentation \(0\);\s*if \(retain == Decision::held\) return;/);
 assert.match(e,/soundPresentationBindingGeneration == frame->comparison_generation/);
 assert.match(src('PluginEditorCapture.cpp'),/measureLiveSelected\(\) && \(soundPresentationBusy/);
});
test('Reset invalidates every editor display stamp without changing measurement reset result',()=>{
 const p=src('PluginProcessorMeter.cpp').split('::resetMeterSession()')[1].split('::clearMeterPeakClipHolds')[0];
 assert.match(p,/!kirin_hypha_reset_meter_session \(hyphaHandle\)\) return false/);
 assert.equal((p.match(/analysisPresentationReset.fetch_add/g)||[]).length,1);
 assert.match(src('HyphaAnalysisPresentationGate.h'),/reset == other.reset/);
 assert.match(src('PluginProcessorAnalysis.cpp'),/reset != analysisPresentationReset.load/);
 const capture=src('PluginEditorCapture.cpp');
 assert.match(capture,/analysisLastPresentedSource\.same \(processorRef.analysisPresentationSource\(\)\)/);
 assert.match(capture,/soundLastPresentedSource\.same \(processorRef.analysisPresentationSource\(\)\)/);
});

test('SOUND exact cache contention maps to busy, true missing proof stays missing',()=>{
 const f=read('crates/kirin_measure/src/time_exchange_access.rs');
 for(const name of ['time_comparison_presentation','paired_sound_window_presentation']){
  const p=f.split('pub fn '+name+'(')[1].split('\n    }')[0];
  assert.equal((p.match(/self.delta.try_lock\(/g)||[]).length,1);
  assert.match(p,/TryLockError::WouldBlock => true/);
  assert.match(p,/TryLockError::Poisoned\(_\) => false/);
 }
 const r=read('crates/kirin_hypha_ffi/src/time_measure_sound_ffi.rs').split('fn read_presentation(')[1].split('/// UI only')[0];
 assert.match(r,/time_comparison_presentation/);
 assert.match(r,/paired_sound_window_presentation/);
 assert.match(r,/presentation_authority\(engine\)/);
 assert.match(r,/map_err\(\|busy\| \(UNAVAILABLE, if busy \{ 1 \} else \{ 2 \}\)\)/);
 const a=read('crates/kirin_hypha_ffi/src/time_snapshot_ffi.rs').split('fn presentation_authority(')[1].split('#[path')[0];
 assert.match(a,/pair_binding.try_observation_snapshot\(\).ok_or\(2u8\)/);
});
test('SPACE and VU/LEVEL expiry semantics are unchanged; export admission observes actual busy only',()=>{
 const h=src('HyphaSpaceLiveDisplay.h');
 assert.match(h,/busyRead = result == Read::busy/);
 assert.match(h,/result == Read::empty \|\| \(result == Read::busy && snapshot.expired \(nanos\)\)/);
 assert.match(h,/busyForCapture\(\) const noexcept \{ return running\(\) && busyRead;/);
 const v=src('HyphaSessionCoverage.cpp');
 assert.match(v,/sessionBusyForCapture = status == KIRIN_SNAPSHOT_BUSY/);
 assert.match(v,/sessionPresentation.decide \(\{ frame, coverage, status, packetReady \}, nowMs\)/);
 assert.match(src('PluginEditorCapture.cpp'),/spacePresentationBusyForCapture\(\) \|\| observatoryView.sessionPresentationBusyForCapture\(\)/);
});
