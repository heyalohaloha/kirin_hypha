import test from 'node:test';
import assert from 'node:assert/strict';
import {readSplitSource as readFileSync} from './h830/read_split_source.mjs';

test('format recovery stages outside both callback fences and rechecks before publication', () => {
  const read = file => readFileSync(new URL('../juce_shell/src/' + file, import.meta.url), 'utf8').replace(/\r\n/g, '\n');
  const code = read('PluginProcessorFormat.cpp');
  const entry = code.slice(code.indexOf('void KirinHyphaProcessorBase::applyHeldFormatIfRecordReleased()'));
  const snapshot = entry.indexOf('const juce::ScopedTryLock fence (getCallbackLock());');
  const staging = entry.indexOf('\n    }\n', snapshot);
  const publish = entry.indexOf('const juce::ScopedLock fence (getCallbackLock());');
  assert.ok(snapshot > 0 && staging > snapshot && publish > staging);
  assert.match(entry.slice(0, snapshot), /! heldFormat\.held \|\| hyphaHandle == nullptr\s*\|\| kirin_hypha_is_recording \(hyphaHandle\)\)\s*return;/);
  const capture = entry.slice(snapshot, staging);
  const apply = entry.slice(publish);
  for (const scope of [capture, apply]) {
    assert.match(scope, /ScopedTryLock owner \(handleLock\);[\s\S]*?if \(! owner\.isLocked\(\) (?:\|\| ! swap\.isLocked\(\) )?\|\| ! heldFormat\.held[\s\S]*?kirin_hypha_is_recording \(hyphaHandle\)\) return;/);
    assert.doesNotMatch(scope, /ScopedLock \w+ \(handleLock\)|kirin_hypha_load_license|prepareIngressScratch|createEngineForRoles/);
  }
  assert.match(capture, /if \(! fence\.isLocked\(\)\) return;[\s\S]*plan\.request = heldFormat;/);
  assert.match(entry.slice(staging, publish), /plan\.license = kirin_hypha_load_license\(\);[\s\S]*prepareIngressScratch[\s\S]*createEngineForRoles/);
  assert.match(apply, /hyphaHandle != plan\.previous[\s\S]*!= plan\.generation[\s\S]*heldFormat\.sampleRate != plan\.request\.sampleRate[\s\S]*heldFormat\.maxBlockFrames != plan\.request\.maxBlockFrames[\s\S]*return;[\s\S]*prepareEngineForHost \(plan\.request\.sampleRate, plan\.request\.maxBlockFrames, &plan\);/);
  // The callback fence is held here: an audition's own lock is tried, never waited for.
  assert.match(apply, /ScopedTryLock swap \(engineSwapLock\);[\s\S]*?\|\| ! swap\.isLocked\(\)[\s\S]*?return;/);
  assert.match(code, /staged != nullptr \? staged->license : kirin_hypha_load_license\(\)/);
  assert.match(read('PluginProcessorService.cpp'), /! measurementFormatHeld\(\)[\s\S]*?stopTimer\(\)/);
});

test('host release and a new meter geometry retire the input lamp without stopping Record', () => {
  const read = file => readFileSync(new URL('../juce_shell/src/' + file, import.meta.url), 'utf8');
  const release = read('PluginProcessor.cpp').split('::releaseResources()')[1].split('::updateTrackProperties')[0];
  assert.match(release, /liveInputPresent\.store \(false, std::memory_order_relaxed\);/);
  assert.match(release, /signalMeasureCallback.invalidateForNativeRelease \(SignalEnd::released\);/);
  assert.doesNotMatch(release, /kirin_hypha_destroy|kirin_hypha_stop_record/);
  const prepare = read('PluginProcessorFormat.cpp');
  assert.match(prepare, /if \(! continuingAu\)\s*\{\s*liveInputPresent\.store \(false,[\s\S]{0,200}vuLiveTap.prepare[\s\S]{0,100}spaceLiveTap.prepare/);
  assert.match(read('ProcessorAudioCallback.h'), /liveInputPresent\.store \(! stateSilent, std::memory_order_relaxed\)/);
});

test('worker restart decisions stay on the watchdog, not a retained UI Record action',()=>{
 const k=f=>readFileSync(new URL('../crates/kirin_measure/src/'+f,import.meta.url),'utf8');
 const w=k('watchdog.rs');
 assert.match(w,/cur_measure.is_finished\(\) && !watchdog_shutdown.load/);
 assert.match(w,/io_handle.is_finished\(\) && !watchdog_shutdown.load/);
 assert.match(w,/map\(\|h\| h.handle.is_finished\(\)\)/);
 assert.match(w,/restart_io\(Arc::clone\(io_shutdown\)\)/);
 const ui=readFileSync(new URL('../juce_shell/src/PluginEditorLifecycle.cpp',import.meta.url),'utf8');
 assert.doesNotMatch(ui,/restart_io\(|spawn_watchdog\(/);
});


test("host lifecycle zero frames is not an audio bus failure; deployed layout stays bounded", () => {
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessor.cpp",import.meta.url),"utf8"); for (const s of ["supportsProduction (layouts)", "::releaseResources()", "processBlockBypassed (juce::AudioBuffer<double>"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/ProcessorAudioCallback.h",import.meta.url),"utf8"); for (const s of ["frames != 0", "handleEmptyVst3ParameterFlush", "nullptr, 0, static_cast<std::uint32_t> (channels)"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorFormat.cpp",import.meta.url),"utf8"); for (const s of ["::prepareToPlay (double sampleRate, int samplesPerBlock)", "preparedHostBlockFrames (samplesPerBlock)", "getTotalNumInputChannels()"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../juce_shell/src/PluginProcessorState.cpp",import.meta.url),"utf8"); for (const s of ["void KirinHyphaProcessorBase::getStateInformation", "const juce::ScopedLock pairLock", "copyXmlToBinary (xml, destData)"]) assert.ok(x.includes(s), s); }
});


test("LEVEL Crest and silence unit controls do not broaden archived EBU claims", () => {
    { const x=readFileSync(new URL("../crates/kirin_measure/tests/ebu_v05_reference.rs",import.meta.url),"utf8"); for (const s of ["level_six_rates_and_layouts_keep_crest_and_silence_separate", "level_crest_is_sample_peak_over_unweighted_rms_not_dbtp", "[44_100, 48_000, 88_200, 96_000, 176_400, 192_000]", "Crest requirement in EBU"]) assert.ok(x.includes(s), s); }
    { const x=readFileSync(new URL("../crates/kirin_measure/src/stereo_meter.rs",import.meta.url),"utf8"); for (const s of ["OBSERVATIONS_PER_TP_WINDOW: usize = 4", "OBSERVATIONS_PER_VU_WINDOW: usize = 3"]) assert.ok(x.includes(s), s); }
});

test('no product processor meters its whole input a second time for a result nobody takes',()=>{
 const root=new URL('../juce_shell/src/',import.meta.url);
 for (const f of ['PluginProcessor.cpp','PluginProcessor.h','PluginProcessorFormat.cpp','ProcessorAudioCallback.h','ProcessorBlindLiveMembers.h'])
  assert.doesNotMatch(readFileSync(new URL(f,root),'utf8'),/[pP]laybackIngress/,f);
});

test('what the callback remembers of its input is written by the callback alone, and starts anew with each format', () => {
  const read = file => readFileSync(new URL('../juce_shell/src/reference_audition/' + file, import.meta.url), 'utf8');
  const realtime = read('ReferenceComparisonRealtime.cpp');
  const others = ['ReferenceComparisonController.cpp', 'ReferenceComparisonPending.cpp', 'ReferenceComparisonRoles.cpp',
    'ReferenceComparisonStartIntent.cpp', 'ReferenceResumePolicy.cpp'].map(read).join('\n');
  assert.doesNotMatch(others, /\brt(Playing|InputAllowed|InputObserved|InputFormat)\b/);
  const configure = read('ReferenceComparisonController.cpp').split('::configure (RuntimeIdentity')[1].split('::savedSettings()')[0];
  assert.match(configure, /pendingInputSafety\.store \(-1[\s\S]*inputFormat\.fetch_add \(1/, 'the callback is told last');
  for (const entry of ['::observeTransport (', '::observeAInput ('])
    assert.match(realtime.split(entry)[1].slice(0, 420), /\{\s*meetInputFormatRealtime\(\);/, entry);
});
