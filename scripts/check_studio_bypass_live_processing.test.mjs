import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
const src = f => fs.readFileSync(new URL('../juce_shell/src/'+f, import.meta.url),'utf8');
test('Hybrid VU SHARP and four-second capture offer require a recent callback, not held transport or signal level', () => {
 const p=src('PluginProcessor.h');
 assert.match(p,/bool activelyProcessingPlayback\(\) const\s*\{\s*return isPlaying\(\) && hostTransportReport\(\) == HostTransportReport::playing && heartbeatLive\(\) && ! isNonRealtime\(\)\s*&& signalStateLive\(\) != KIRIN_SIGNAL_STATE_BYPASSED;/);
 assert.match(src('PluginProcessorPairing.cpp'), /if \(! activelyProcessingPlayback\(\)\) return Admission::playbackRequired;/);
 assert.match(src('PluginProcessor.cpp'), /hostClockProbe\.publish \(\{\}, 0\.0, 0, 0\);[\s\S]+ClockSource::unknown/);
 assert.match(src('PluginEditorAnalysis.cpp'),/observatoryView\.lu\(\)\.available\(\) && processorRef\.activelyProcessingPlayback\(\)\)/);
 assert.match(src('PluginEditorInformation.cpp'),/Capture one exact 4 s PRE\/POST range",\s*processorRef\.activelyProcessingPlayback\(\)/);
});

// REAPER and shared callback contracts.
const read = file => fs.readFileSync(new URL('../juce_shell/src/' + file, import.meta.url), 'utf8');

function between(source, start, end) {
  const from = source.indexOf(start);
  const to = source.indexOf(end, from + start.length);
  assert.ok(from >= 0 && to > from, start + ' through ' + end);
  return source.slice(from, to);
}

test('zero length cannot republish VU or replace SPACE, but still reaches ordinary ingress', () => {
  const source = read('PluginProcessorMeasurementIngress.cpp');
  const body = between(source, '::feedMeasurementInput (', '::feedNoMeasurement (');
  const vu = between(body, 'if (externalVu && windowNumFrames != 0)', 'else if (! externalVu)');
  assert.match(vu, /publishWatchVu49 [^;]+;\s*const auto vu = vuLiveTap.readEndpoint\(\);[\s\S]+kirin_hypha_watch_vu_publish_batch/);
  assert.equal(body.match(/kirin_hypha_watch_vu_publish_batch/g)?.length, 1);
  assert.match(body, /if \(windowNumFrames != 0\)\s*spaceLiveTap.push \([^;]+;\s*}\s*else spaceLiveTap.interrupt\(\);/);
  assert.match(body, /kirin_hypha_note_capture_window [^;]+;[\s\S]+return kirin_hypha_push_samples \(hyphaHandle, interleaveScratch.data\(\), \(size_t\) windowNumFrames/);
  assert.doesNotMatch(body, /if \([^)]*windowNumFrames == 0\)\s*return/);
});

test('APP distinguishes parameter flush from rejected input before consuming audio', () => {
  const source = read('app_compare/AppCompareRefOutput.h');
  const allow = between(source, 'static constexpr bool allowed', 'template<class Clock, class BeforeOutput>');
  assert.match(allow, /! c.offline && ! c.bypassed && ! c.hostRecording && ! c.otherOutput/);
  assert.doesNotMatch(allow, /c\.playing/);
  const body = between(source, 'bool renderApp (', 'private:');
  const gate = between(body, 'const bool discard', 'const bool complete');
  assert.match(gate, /! allowed \(callback\)[\s\S]+frames < 0[\s\S]+if \(discard \|\| frames == 0\)/);
  assert.match(gate, /if \(! discard\) return emptyOutput\(\);\s*audioReader.drain \(\*receiver, readClock \(clock\)\);\s*return noOutput\(\);/);
  assert.match(source, /emptyOutput\(\) noexcept \{ outputEpoch.store \(0, std::memory_order_release\); return false; \}/);
  assert.match(body, /monitorInterrupted.load [^;]+monitor.discontinuePcm\(\); quietFrames = 0/);
  assert.doesNotMatch(gate, /frames < 1|beforeOutput\(\)|out\[ch\]\[i\] =/);
  assert.match(body, /audioReader.assemble[\s\S]+beforeOutput\(\);[\s\S]+! audioReader.current[\s\S]+out\[ch\]\[i\] =/);
  assert.match(read('app_compare/AppCompareRefBlockReader.h'), /authorizeTransientOutput \(lease, storage->timestamps\[read\], now\)[\s\S]+authorizeTransientOutput \(packet, now\)/);
});

test('direct wrapper bypass retires meter and audition evidence for both precisions', () => {
  const source = read('PluginProcessor.cpp');
  const fence = between(source, '::fenceDirectHostBypass (', '::processBlockBypassed (');
  assert.match(fence, /HostTransportReport::absent[\s\S]+liveInputPresent.store \(false,[\s\S]+hostResetGeneration.fetch_add/);
  const timing = between(read('PluginProcessorLifecycle.cpp'), '::retireHostTiming()', '#endif');
  assert.match(timing, /reaper.invalidateForBypass\(\);[\s\S]+Role::Pre[\s\S]+feeder.feed \(\*ring, \{\}, nullptr, 0\)/);
  assert.match(between(source, '::releaseResources()', '::updateTrackProperties'), /HostTransportReport::absent[\s\S]+reaper.needsService\(\)\) retireHostTiming\(\);/);
  assert.match(fence, /retireHostTiming\(\);[\s\S]+if \(isNonRealtime\(\)\) referenceAuditionController->noteOfflineRender/);
  // The play state is read anew in every block and stays readable; the PDC token ends.
  assert.match(read('live_compare/ReaperPdcAdapter.h'), /invalidateForBypass\(\) noexcept \{ mailbox\.invalidate\(\); \}/);
  assert.match(fence, /ring.withRealtime [^}]+renderer.revokeTiming\(\);\s*}\);\s*liveCompare.preAudible.store \(false,/);
  assert.match(fence, /KIRIN_SIGNAL_STATE_BYPASSED[\s\S]+feedNoMeasurement[\s\S]+noteBypassedBlock\(\);[\s\S]+noteHostBlockWithoutPostAppOutput\(\);/);
  assert.match(read('reference_audition/ReferenceComparisonController.h'), /noteBypassedBlock\(\) noexcept \{ renderedSlot.store \(0,/);
  assert.match(read('PluginProcessorAudition.cpp'), /appRefOutput.noteHostBlockWithoutApp \(silent\);[\s\S]+appRefOutput.discardQueuedAudio/);
  assert.match(read('app_compare/AppCompareRefOutput.h'), /discardQueuedAudio [^{]+\{[^}]+access.owns && armed\(\)\) audioReader.drain/);
  const retire = between(read('PluginProcessorMeasurementIngress.cpp'), '::feedNoMeasurement (', '::pushPairedAnalysis (');
  assert.match(retire, /vuLiveTap.interrupt[\s\S]+kirin_hypha_watch_vu_publish [^;]+;[\s\S]+spaceLiveTap.interrupt/);
  for (const precision of ['float', 'double']) {
    const entry = between(source, '::processBlockBypassed (juce::AudioBuffer<' + precision + '>', 'juce::AudioProcessor::processBlockBypassed');
    assert.match(entry, /if \(fenceDirectHostBypass \(buffer\)\) return;/);
  }
});

test('offline direct bypass revokes measurement without entering the realtime mute fence', () => {
  const fence = between(read('PluginProcessor.cpp'), '::fenceDirectHostBypass (', '::processBlockBypassed (');
  assert.match(fence, /if \(isNonRealtime\(\)\)\s*\{\s*signalMeasureCallback.invalidateForNativeRelease \(SignalEnd::offlineRender\);\s*return false;\s*\}[\s\S]+return processSignalReleaseOnly/);
  const early = fence.slice(0, fence.indexOf('if (isNonRealtime())'));
  assert.doesNotMatch(early, /withoutUsableNativePath|buffer\.(clear|setSample|getWritePointer)/);
  const release = between(read('ProcessorAudioCallback.h'), '::processSignalReleaseOnly (', '::processSignalReleaseOnly<double>');
  assert.match(release, /if \(offline\)\s*\{\s*signalMeasureCallback.invalidateForNativeRelease \(SignalEnd::offlineRender\);\s*return false;\s*\}[\s\S]+getPlayHead\(\)[\s\S]+withoutUsableNativePath/);
  assert.doesNotMatch(release, /readHostProcessClock|hostProcessHeartbeat|hostClockProbe|kirin_hypha_note_post_transport/);
  const endpoint = read('signal/ProductEndpoint.h');
  assert.match(endpoint, /if \(! post\) return false;\s*if \(cause == wait_cause::Cause::offlineRender\) return false;[\s\S]+f.channels = 0;[\s\S]+process64 \(&p.lease, &f, nullptr, nullptr\)/);
  assert.match(endpoint, /if \(cleared\) \{ returnFade.muted\(\); pcm.clear\(\); \}/);
  assert.match(read('PluginProcessorPrecision.cpp'), /if \(offline\) return;[\s\S]+buffer.setSample/);
});

test('saving preserves auditions, accepted restore retires them even for identical settings', () => {
  const source = read('PluginProcessorState.cpp');
  const save = between(source, '::getStateInformation (', '::setStateInformation (');
  assert.doesNotMatch(save, /chooseApp|returnForTrack|localBlindProductSession.invalidate|restoringState/);
  assert.match(save, /live_listen_pre/);
  const restore = source.slice(source.indexOf('::setStateInformation ('));
  assert.match(restore, /restoringState\(\)[\s\S]+if \(restored\)[\s\S]+if \(role == Role::Post\)\s*\{\s*localBlindProductSession.invalidate\(\);[\s\S]+appRefOutput.chooseApp \(false\);\s*appRefOutput.returnForTrack\(\);[\s\S]+setMeterContextPreference/);
  assert.doesNotMatch(restore, /chooseApp \(true\)|startLiveCompare/);
  assert.match(read('PluginProcessorPostApp.cpp'), /result == Result::accepted[\s\S]+Action::listenApp[\s\S]+appRefOutput.chooseApp \(true\)/);
});

const rust = name => fs.readFileSync(new URL('../crates/' + name, import.meta.url), 'utf8');
const ffi = name => rust('kirin_hypha_ffi/src/' + name + '.rs');

test('a whole Reference callback fits the prepared copies and publishes A once', () => {
  const ref = name => read('reference_audition/' + name);
  assert.match(ref('ReferenceBlockLimit.h'), /referenceBlockFrames = 32'768;/);
  assert.match(ref('ReferenceRuntimeV2Controller.h'), /array<float, referenceBlockFrames>/);
  assert.match(ref('ReferenceComparisonController.h'), /handoffBlend \{ 2, referenceBlockFrames \}/);
  for (const file of ['ReferenceRuntimeV2Realtime.cpp', 'ReferenceComparisonRealtime.cpp', 'ReferenceAInputRelay.h'])
    assert.match(ref(file), /frames > referenceBlockFrames/);
  const capture = between(ref('ReferenceRuntimeACapture.cpp'), 'const auto frames = input.getNumSamples()', 'void RuntimeACapture::discardQueued');
  assert.match(capture, /frames <= referenceBlockFrames[\s\S]+slots > freeSlots[\s\S]+return;[\s\S]+offset < frames; offset \+= maximumBlockFrames/);
  assert.match(capture, /startSample \+ offset, count, channels, generation[\s\S]+\[offset \+ frame\][\s\S]+writeSlot.store \(nextWrite, std::memory_order_release\)/);
  assert.equal(capture.match(/writeSlot.store/g)?.length, 1);
  assert.doesNotMatch(capture, /make_unique|resize\(|setSize|new |lock_guard/);
});

test('APP host assembly accepts 64 small packets without enlarging the wire block', () => {
  const reader = read('app_compare/AppCompareRefBlockReader.h');
  const slots = Number(reader.match(/packetSlots = (\d+);/)[1]);
  const frames = Number(reader.match(/maxFrames = (\d+);/)[1]);
  assert.equal(frames, 8192);
  assert.equal(slots * 128, frames);
  assert.match(reader, /frames > maxFrames[\s\S]+queued < frames[\s\S]+oldestCapture = std::min[\s\S]+! current \(receiver, now\)/);
  assert.match(read('app_compare/PostAppMatchQueue.h'), /2 \* RefBlockReader::maxFrames/);
  assert.match(read('app_compare/PostAppMatch.h'), /std::min\(4096, tick - off\)/);
  assert.match(read('app_compare/AppCompareRefOutput.h'), /AppMonitor<RefBlockReader::maxFrames>/);
});

test('manual SIGNAL follows the resolved plan and finished receipts through the POST save gate', () => {
  const packet = ffi('measure_product_signal_file');
  assert.match(ffi('measure_signal_product'), /descriptor\.resolve[\s\S]+descriptor, t.digest[\s\S]+p.phase.signal_export = signal_export/);
  assert.match(ffi('measure_product_handoff'), /phase.signal_export = self.phase.signal_export/);
  assert.match(packet, /read_result\(owner\)\?[\s\S]+Schedule::Finished[\s\S]+point.count != d.repeats[\s\S]+t.digest != digest[\s\S]+t.body_frames.get\(\) != plan.duration_samples/);
  assert.match(packet, /packet.key != \[run, plan, generation, receipt\][\s\S]+begin_local_result[\s\S]+endpoint.complete[\s\S]+RunState::Ready/);
  assert.doesNotMatch(packet, /SignalKind::Sweep|std::fs/);
  assert.match(read('signal/ProductPair.h'), /ownerService[\s\S]+kirin_hypha_product_result[\s\S]+kirin_hypha_signal_file_copy/);
  assert.match(read('signal/ProductController.cpp'), /takeSignalFile[\s\S]+signal\.standaloneReceipt = file[\s\S]+sameSelection[\s\S]+signalFileRevision == productRevision[\s\S]+signalFilePair[\s\S]+signalFileFormat == liveCompare\.resultFormat\.number[\s\S]+authority\.restoring\(\)[\s\S]+kirin_hypha_signal_file_accept/);
  // One receipt for every result kind, taken before the kinds are told apart.
  assert.match(read('signal/ProductController.cpp'), /signal\.takeRequested = false;[\s\S]+kirin_hypha_signal_file_accept[\s\S]+point\.kind >= 40/);
  assert.equal(read('signal/ProductController.cpp').split('kirin_hypha_signal_file_accept').length, 2);
  assert.match(read('signal/ProductSignalTypes.h'), /fileResultVisible[\s\S]+standaloneReceipt != 0 && ! takeRequested && ! takeInterrupted[\s\S]+startTake[\s\S]+standaloneReceipt = 0/);
  assert.match(read('HyphaObservatoryMeasure.h'), /displayedMeasureMode != 2 \|\| measurement.signal.fileResultVisible\(\)/);
  assert.match(read('PluginProcessorService.cpp'), /mode == 2u && \(! productSnapshot.signal.standaloneReceipt[\s\S]+signalFilePair != restoreOrPairTicket\(\)[\s\S]+signalFileFormat != liveCompare.resultFormat\.number/);
});

test('REAPER processing time stays separate from presentation evidence', () => {
  const bridge = read('HyphaWatchVu49Publish.h');
  assert.match(bridge, /block->generation, block->renderCallbackNanos,\s*block->firstFrame/);
  assert.match(ffi('watch_fast_vu_ffi'), /publish_live_vu_checkpoints/);
  assert.doesNotMatch(ffi('watch_fast_vu_ffi'), /observe_live_vu_presentation/);
});

test('local Blind validates the transport on empty callbacks without counting playback', () => {
  const slot = read('local_blind/ExactRangeCaptureSlot.h');
  assert.match(slot, /clock\.bypassed[\s\S]+! clock\.realtime[\s\S]+! value\.clock\.accept \(clock\)[\s\S]+clock\.frames == 0[\s\S]+CaptureFailure::format[\s\S]+else\s+value\.capture->push/);
  assert.match(read('local_blind/CaptureClockGuard.h'), /value\.frames < 0[\s\S]+value\.frames == 0\) return true;\s+initialized = true;[\s\S]+value\.position != nextPosition[\s\S]+value\.outputLatency != outputLatency/);
  const trial = read('local_blind/LocalBlindTrial.cpp');
  assert.match(trial, /if \(! block\.realtime \|\| block\.bypassed\)\s+invalidate \(TrialFailure::transport\);[\s\S]+frames != 0 && ! inputLayout[\s\S]+TrialFailure::clock[\s\S]+if \(! block\.playing\)[\s\S]+if \(frames == 0\) return TrialOutput::untouched;/);
  const fence = between(read('PluginProcessor.cpp'), '::fenceDirectHostBypass (', '::processBlockBypassed (');
  assert.match(fence, /excluded\.bypassed = true;\s+localBlindCapture\.process \(nullptr, 0, excluded, 0\);[\s\S]+block\.bypassed = true;\s+localBlindProductSession\.render \(nullptr, 0, 0, block\);/);
});

test('a parameter flush neither hides an audio gap nor clears the live DAW input lamp', () => {
  assert.match(read('live_compare/LiveCompareClock.h'), /nowNanos - previousNanos[\s\S]+if \(frames == 0\) return gap;[\s\S]+previousNanos = nowNanos;\s+previousFrames = frames;/);
  const lamp = between(read('app_compare/AppCompareRefOutput.h'), 'void noteDAW (', 'void noteMatchTick (');
  assert.match(lamp, /if \(live && frames == 0 && channels > 0 && channels <= 2\) return;[\s\S]+frames > 0[\s\S]+dawPresent\.store \(signal/);
});

test('only continuous REAPER parameter events keep the W5 and paired analysis window', () => {
  const source = read('ProcessorAudioCallback.h');
  const observe = between(source, 'const bool projectWatch =', 'if (!work.ran && projectWatch)');
  assert.ok(source.indexOf('const bool blockAccepted = feedMeasurementInput') < source.indexOf(observe));
  assert.match(observe, /ClockAuthority::certifiedProject[\s\S]+projectWatch && liveCompare\.watchFlush\.observe/);
  assert.match(observe, /pushBuffer && ! recording && ! bypassed && ! nonRealtimeMode && ! isHostRecording/);
  assert.match(observe, /! liveCompare\.candidate\.receiver\.hasPublishedRealtime[\s\S]+! liveCompare\.authority\.restoring/);
  assert.match(observe, /KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE[\s\S]+optionalInputFrames != 0[\s\S]+! liveCompare\.gaps\.observe/);
  assert.match(observe, /hostResetGeneration\.load[^;]+authority\.ticket\(\)[^;]+processComparisonPaths \([^;]+true\);\s*return;/);
  assert.doesNotMatch(observe, /pushPairedAnalysis|invalidThrough|linearCurrentGeneration|\.store \(/);
  const guard = read('live_compare/ReaperWatchFlush.h');
  assert.match(guard, /frames == 0 && linear && armed && adjacent && format == epoch && reset == discontinuity[\s\S]+ticket == authority[\s\S]+c\.positionSamples == end/);
  assert.match(guard, /c\.inputPresentationSamples == pcm\.inputPresentationSamples[\s\S]+c\.outputPresentationSamples == pcm\.outputPresentationSamples[\s\S]+return true;\s+armed = linear && frames > 0/);
  assert.match(read('PluginProcessorAudition.cpp'), /appRefOutput\.render[\s\S]+if \(parameterFlush\) return;[\s\S]+ordinaryPostUnchanged = false;[\s\S]+if \(parameterFlush\) return;[\s\S]+processLiveCompare/);
});

test('Work attachment validates both identifiers and age before publishing a request', () => {
  const source = read('CaptureWorkAttachment.cpp');
  assert.match(source, /attachmentUuid \(value.workId\) && attachmentUuid \(value.bindingId\)\s+&& pre_display::safeId \(value.runtimeInstanceId\)/);
  assert.match(source, /captured - requested <= 10'000 && requested - captured <= 300'000/);
  assert.match(source, /! captureTimeAccepted \(descriptor.capturedAtMs,[^;]+return WorkAttachmentSubmit::invalidCapture/);
  assert.match(source, /! startThread [^{]+\{[^}]+pending.reset\(\);\s+inFlight = false;/);
  assert.match(source, /! captureTimeAccepted \(job.descriptor.capturedAtMs, job.requestedAtMs\)\) return false;[\s\S]+writeMemoryAtomically \(artifact,[\s\S]+writeJsonAtomically \(requestFile/);
});


test('the finished standalone SIGNAL document reaches the regular POST file action', () => {
  const registry = read('signal/ProductRegistry.cpp');
  const fileRead = read('signal/ProductRegistryFileRead.h');
  const collect = read('signal/ProductRegistryCollect.h');
  assert.match(registry, /#include "ProductRegistryCollect\.h"/);
  assert.match(collect,/stageResult && stageResult->hasResult && result\.run == post->second\.assignment[\s\S]{0,280}result\.receipt == pair->prepared\.pair\.take[\s\S]{0,280}result\.generation == pair->prepared\.pair\.generation && pair->live\(\)/);
  assert.match(collect,/member\.recent = result;[\s\S]{0,240}member\.recentSignal = std::move \(stageResult->signal\)/);
  assert.match(registry, /readSignal = std::move \(it->second.recentSignal\)/);
  assert.match(registry, /#include "ProductRegistryFileRead\.h"/);
  assert.match(fileRead, /output = std::move \(it->second.readSignal\)/);
  const service = read('PluginProcessorService.cpp');
  const offer = between(service, '::measureFilePresentation()', '::measureResultTime (');
  assert.match(offer, /Role::Post[\s\S]+kirin_hypha_measure_file_presentation_for_mode \(measureFileOwner\(\), mode\)/);
  const freeze = between(service, '::freezeMeasureFile (', '::signalPreReadout()');
  assert.match(freeze, /measureModePreference\(\) == 0u[\s\S]+captureAuto[\s\S]+kirin_hypha_measure_file_write[\s\S]+captureResult/);
  assert.match(read('PluginEditorFeedback.cpp'), /freezeMeasureFile \(request, presentation, frozen\)[\s\S]{0,480}?measureFileWorker.submit/);
  assert.match(read('HyphaMeasureLocalFile.h'), /resultExtension = "\.hyphameasure"/);
});


test("N1042 LOGIC-AU offline/lifecycle source boundary", () => {
    { const x=fs.readFileSync(new URL("../juce_shell/src/PluginProcessorFormat.cpp",import.meta.url),"utf8"); for (const s of ["continuingAu = wrapperType == wrapperType_AudioUnit && ! isNonRealtime()", "lastMeasurementTimelineActive.load"]) assert.ok(x.includes(s), s); }
    { const x=fs.readFileSync(new URL("../juce_shell/src/ProcessorAudioCallback.h",import.meta.url),"utf8"); for (const s of ["if (isNonRealtime())", "!recording && playing && !bypassed && !nonRealtimeMode"]) assert.ok(x.includes(s), s); }
    { const x=fs.readFileSync(new URL("../juce_shell/src/PluginProcessorAudition.cpp",import.meta.url),"utf8"); for (const s of ["! bypassed && ! nonRealtimeMode", "clock.playing && hostTransportReport() == HostTransportReport::playing"]) assert.ok(x.includes(s), s); }
});


test("N1043 CUBASE-NUENDO-VST3 offline/lifecycle source boundary", () => {
    { const x=fs.readFileSync(new URL("../juce_shell/src/PluginProcessorHostClock.cpp",import.meta.url),"utf8"); for (const s of ["pos->getKirinVst3ProcessMode()", "wrapperType_VST3"]) assert.ok(x.includes(s), s); }
    { const x=fs.readFileSync(new URL("../juce_shell/src/ProcessorAudioCallback.h",import.meta.url),"utf8"); for (const s of ["if (isNonRealtime())", "!recording && playing && !bypassed && !nonRealtimeMode"]) assert.ok(x.includes(s), s); }
    { const x=fs.readFileSync(new URL("../juce_shell/src/PluginProcessorAudition.cpp",import.meta.url),"utf8"); for (const s of ["! bypassed && ! nonRealtimeMode", "clock.playing && hostTransportReport() == HostTransportReport::playing"]) assert.ok(x.includes(s), s); }
});


test("N1044 REAPER-VST3 offline/lifecycle source boundary", () => {
    { const x=fs.readFileSync(new URL("../juce_shell/src/PluginProcessor.cpp",import.meta.url),"utf8"); for (const s of ["nativeHostContext.reaper.needsService()"]) assert.ok(x.includes(s), s); }
    { const x=fs.readFileSync(new URL("../juce_shell/src/ProcessorAudioCallback.h",import.meta.url),"utf8"); for (const s of ["if (isNonRealtime())", "!recording && playing && !bypassed && !nonRealtimeMode"]) assert.ok(x.includes(s), s); }
    { const x=fs.readFileSync(new URL("../juce_shell/src/PluginProcessorAudition.cpp",import.meta.url),"utf8"); for (const s of ["! bypassed && ! nonRealtimeMode", "clock.playing && hostTransportReport() == HostTransportReport::playing"]) assert.ok(x.includes(s), s); }
});


test("N1045 STUDIO-VST3 offline/lifecycle source boundary", () => {
    { const x=fs.readFileSync(new URL("../juce_shell/src/PluginProcessor.cpp",import.meta.url),"utf8"); for (const s of ["hostComponentActivationChanged", "prepareToPlay rebuild", "releaseResources()"]) assert.ok(x.includes(s), s); }
    { const x=fs.readFileSync(new URL("../juce_shell/src/ProcessorAudioCallback.h",import.meta.url),"utf8"); for (const s of ["if (isNonRealtime())", "!recording && playing && !bypassed && !nonRealtimeMode"]) assert.ok(x.includes(s), s); }
    { const x=fs.readFileSync(new URL("../juce_shell/src/PluginProcessorAudition.cpp",import.meta.url),"utf8"); for (const s of ["! bypassed && ! nonRealtimeMode", "clock.playing && hostTransportReport() == HostTransportReport::playing"]) assert.ok(x.includes(s), s); }
});


test("N1046 SONAR-CAKEWALK-VST3 offline/lifecycle source boundary", () => {
    { const x=fs.readFileSync(new URL("../juce_shell/src/PluginProcessorPrecision.cpp",import.meta.url),"utf8"); for (const s of ["frames > precisionScratchFrames", "if (offline) return;"]) assert.ok(x.includes(s), s); }
    { const x=fs.readFileSync(new URL("../juce_shell/src/ProcessorAudioCallback.h",import.meta.url),"utf8"); for (const s of ["if (isNonRealtime())", "!recording && playing && !bypassed && !nonRealtimeMode"]) assert.ok(x.includes(s), s); }
    { const x=fs.readFileSync(new URL("../juce_shell/src/PluginProcessorAudition.cpp",import.meta.url),"utf8"); for (const s of ["! bypassed && ! nonRealtimeMode", "clock.playing && hostTransportReport() == HostTransportReport::playing"]) assert.ok(x.includes(s), s); }
});


test("N1057 local BLIND keeps the true offline reason rather than recovery copy", () => {
    { const x=fs.readFileSync(new URL("../juce_shell/src/PluginProcessorPairing.cpp",import.meta.url),"utf8"); for (const s of ["case Reason::offlineRender:       return Admission::offlineRender"]) assert.ok(x.includes(s), s); }
    { const x=fs.readFileSync(new URL("../juce_shell/src/HyphaLocalBlindAdmissionText.h",import.meta.url),"utf8"); for (const s of ["case A::offlineRender: return \"Wait for render to end\""]) assert.ok(x.includes(s), s); }
    { const x=fs.readFileSync(new URL("../juce_shell/src/OutputOwnership.h",import.meta.url),"utf8"); for (const s of ["offlineRender,", "/* localBlind   */ { L,     O,"]) assert.ok(x.includes(s), s); }
});
