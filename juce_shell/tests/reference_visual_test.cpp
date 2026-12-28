#include "ReferenceControllerTestAccess.h"
#include "../src/reference_audition/ReferenceTestCommitObserver.h"
#include <array>
#include <memory>
#include <mutex>
#include "../src/reference_audition/ReferenceComparisonController.h"
#include "reference_whole_song_fixture.h"
#include "../src/reference_audition/ReferenceVisualObservation.h"
#include "../src/reference_audition/ReferenceAInputRelay.h"
#include "../src/reference_audition/ReferenceVisualAudio.h"
#include "../src/reference_audition/ReferenceSourceRevisionService.h"
#include "reference_rt_probe.h"
#include <thread>
#include <ctime>
#include "ReferenceVisualAudioParity.h"
#include "ReferenceAWindowRuntimeTest.h"
#include "ReferenceMeasuredTargetTest.h"
#include "reference_runtime_test_entries.h"
#include "ReferenceWaitingRevisionTest.h"
void testReferenceVisual (const juce::File& sandbox)
{
    testMeasuredTargets (sandbox);
    for (const auto* scenario : { "overwrite", "missing", "unchanged", "replaced", "finished" })
        verifyWaitingTarget (scenario, sandbox);
    testAWindowTargets (sandbox);
    testAWindowResetRing();
    const auto root = sandbox.getChildFile ("visual"); require (root.createDirectory().wasOk(), "visual fixture directory");
    const auto file = root.getChildFile ("same-song.wav");
    const auto fixture = makeWholeSongFixture (root, file, "recording-visual", "version-visual");
    auto source = std::make_shared<ref::RuntimeSource>();
    source->absolutePath = file.getFullPathName(); source->audio = { 48000, 2, fixture.audio.getNumSamples() };
    const auto rev = fixture.source["file"]["revision"];
    source->revision = { rev["device_id"].toString(), rev["file_id"].toString(), rev["size_bytes"].toString(), rev["mtime_ns"].toString(), rev["ctime_ns"].toString() };
    source->sourceFileSha256 = juce::SHA256 (file).toHexString(); source->sourcePcmSha256 = fixture.pcmHash;
    const auto artifact = fixture.source["measurement"]["detail_artifact"];
    source->measurementArtifact = ref::RuntimeContentReceipt { artifact["relative_path"].toString(), artifact["sha256"].toString(), static_cast<juce::int64> (artifact["bytes"]) };
    ref::RuntimeV2MeasurementRepository measurements (root);
    const auto measurement = measurements.load (*source);
    require (measurement.accepted(), "actual producer waveform/RMS fixture parses");
    ref::VisualBinding map; map.source = source; map.overview = measurement.measurement;
    map.hostRate = 48000; map.channels = 2; map.hostAnchor = 24000; map.aligned = true; map.key = "verified-map-1";
    std::atomic<bool> blockBinding { false }, entered { false };
    std::mutex mapLock;  // 試験のスレッドが map を替え、観測のスレッドが読む
    auto sharedOwner=std::make_shared<ref::ReferenceAnalysis>();
    ref::VisualObservation observation ([&] {
        if (blockBinding) { entered = true; ref::notifyReferenceTestCommit(); while (blockBinding) juce::Thread::sleep (1); }
        const std::lock_guard<std::mutex> lock (mapLock);
        return map;
    },sharedOwner);
    observation.configure (48000, 2);
    const auto enqueueInput=[&](const juce::AudioBuffer<float>& input,std::int64_t position,bool valid) {
        if(!valid) return;
        std::array<float,512> pcm{}; const auto epoch=observation.inputGeneration();
        for(int offset=0;offset<input.getNumSamples();offset+=256) {
            const int count=std::min(256,input.getNumSamples()-offset);
            for(int c=0;c<input.getNumChannels();++c) for(int i=0;i<count;++i) pcm[size_t(i*input.getNumChannels()+c)]=input.getSample(c,offset+i);
            observation.enqueue(pcm.data(),count,input.getNumChannels(),position+offset,epoch,1);
        }
    };
    const auto wait = [&] (const auto& predicate) {
        return hypha::tests::reference_control::waitUntil (std::chrono::steady_clock::now() + std::chrono::minutes (5), [&] {
            const auto state = observation.snapshot(); return state && predicate (*state);
        });
    };
    require (wait ([] (const auto& state) { return !state.observing; }), "hidden view starts without an analysis owner");
    // The native product contract is eight physical analysis owners. Positively fill all
    // eight and reject a ninth instead of discovering capacity by failed allocation.
    constexpr std::size_t expectedAnalysisSlots = 8;
    struct DropVisualOwner
    {
        void operator() (KirinReferenceVisualAdmission* owner) const noexcept
        { kirin_reference_visual_admission_drop (owner); }
    };
    using VisualOwner = std::unique_ptr<KirinReferenceVisualAdmission, DropVisualOwner>;
    std::array<VisualOwner, expectedAnalysisSlots> externalOwners;
    for (auto& owner : externalOwners)
    {
        owner.reset (kirin_reference_visual_admission_create());
        require (owner && kirin_reference_visual_admission_set (owner.get(), true),
                 "every contracted physical analysis slot is available");
    }
    auto* releasedOwner = externalOwners.back().get();
    observation.setPresented (true); juce::Thread::sleep (150);
    require (observation.snapshot() && !observation.snapshot()->observing,
             "a ninth observation may not create a hidden analysis slot");
    require (kirin_reference_visual_admission_set (releasedOwner, false),
             "return exactly one physical owner for the observation");
    require (wait ([] (const auto& state) { return state.observing; }), "view uses the released analysis slot");
    const auto previousPass = observation.snapshot()->pass;
    observation.pauseAdmission();
    ref::ReferenceAnalysis::Lease audition;
    hypha::tests::reference_control::await ([&] { audition=sharedOwner->acquire(); return bool(audition); });
    require(bool(audition),"audition shares the same concrete engine owner");
    observation.resumeObservation();
    require (wait ([&] (const auto& state) { return state.observing && state.pass > previousPass; }), "observation can share admitted audition work");
    const VisualOwner excess (kirin_reference_visual_admission_create());
    require (excess && !kirin_reference_visual_admission_set (excess.get(), true),
             "borrowed observation and audition occupy one slot and a ninth owner is still refused");
    juce::AudioBuffer<float> input (2, 4800);
    const auto feed = [&] (int bin) {
        for (int c = 0; c < 2; ++c) input.copyFrom (c, 0, fixture.audio, c, bin * 4800, 4800);
        beginReferenceRtProbe(); enqueueInput (input, 24000 + bin * 4800, true);
        require (endReferenceRtProbe() == 0, "display copy allocates zero times in callback");
        require (std::memcmp (input.getReadPointer (1,32), fixture.audio.getReadPointer (1,bin*4800+32), sizeof(float)) == 0, "observation preserves original A bits");
        hypha::tests::reference_control::await ([&] { return ! (observation.pendingInput()); });
        require(!observation.pendingInput(),"synthetic host waits for the finite display worker");
    };
    const auto measurementCpu = std::clock();
    for (int i = 0; i < 40; ++i) feed (i);
    require (wait ([] (const auto& state) { return state.bins.size() == 80 && state.bins[39].pass != 0; }), "same-song bins are placed at the verified source position");
    std::cout << "Reference A/B display CPU at 48k stereo=" << 100.0 * double(std::clock()-measurementCpu) / CLOCKS_PER_SEC / 4.0 << "% of one core (4s fixture, includes test copy)\n";
    const auto measured = observation.snapshot();
    for (int i = 0; i < 40; ++i)
    {
        const auto& bin = measured->bins[size_t (i)];
        require (bin.a.frames == 4800 && bin.b.frames == 4800, "same complete A/B bin windows");
        require (std::abs (bin.a.peak[0] - bin.b.peak[0]) < 1e-8 && std::abs (bin.a.rms[1]-bin.b.rms[1]) < 1e-8, "same PCM peak and stereo RMS agree");
        require (std::abs (bin.a.crest_db-bin.b.crest_db) < 0.001, "same sample-peak/RMS Crest");
        if (i < 29) require (std::isnan (bin.a.short_lufs), "short-term values wait for three continuous seconds");
        else require (std::abs (bin.a.short_lufs-bin.b.short_lufs) < 0.001, "same three-second endpoint loudness");
    }
    require (measured->bins[45].pass == 0, "unvisited A is missing, never silent or copied B");
    // 見せ方（追従で動く gain）だけを替えても、測ったもの（bins・pass）は保つ。何を測るか（key）を替えたら作り直す。
    { const std::lock_guard<std::mutex> lock (mapLock); map.gainDb = -3.0; map.matched = true; }
    require (wait ([] (const auto& state) { return std::abs (state.binding.gainDb + 3.0) < 1.0e-9 && state.binding.matched; }),
             "a gain change reaches the display");
    const auto regained = observation.snapshot();
    require (regained->pass == measured->pass && regained->bins.size() == 80 && regained->bins[39].pass == measured->bins[39].pass,
             "a gain change keeps the measured bins and pass");
    // 図の A の窓を替えても測ったものは捨てず、今ある分で集計し直す（止まっていても次の publish で出る）。何を測るか（key）は同じ。
    require (measured->aKirin && measured->aKirin->frames == 40, "the A window holds what was fed");
    { const std::lock_guard<std::mutex> lock (mapLock); map.aDisplayWindowBlocks = 30; }
    require (wait ([] (const auto& state) { return state.aKirin && state.aKirin->wantedFrames == 30; }), "a shorter A window reaches the display");
    { const std::lock_guard<std::mutex> lock (mapLock); map.aDisplayWindowBlocks = 20; }  // 3 秒未満の Cue も伸ばさない（線は画面が出さない）
    require (wait ([] (const auto& state) { return state.aKirin && state.aKirin->wantedFrames == 20 && state.aKirin->frames == 20; }),
             "a short Cue sums only its own length");
    { const std::lock_guard<std::mutex> lock (mapLock); map.aDisplayWindowBlocks = ref::aWindowMaximumBlocks; }
    require (wait ([] (const auto& state) { return state.aKirin && state.aKirin->wantedFrames == ref::aWindowMaximumBlocks; }), "ALL reaches the display");
    const auto widened = observation.snapshot();
    require (widened->aKirin->frames == 40 && widened->pass == measured->pass && widened->bins[39].pass == measured->bins[39].pass
                 && widened->binding.matchWindowBlocks == measured->binding.matchWindowBlocks,
             "changing A's window drops nothing and leaves the MATCH window alone");
    // RESET は A の窓だけを捨てる（観測スレッドで）。V の比較・範囲の帯・指紋は残す。
    observation.resetAWindow();
    require (wait ([] (const auto& state) { return ! state.aKirin; }), "RESET drops A's window");
    const auto emptied = observation.snapshot();
    require (emptied->pass == measured->pass && emptied->bins[39].pass == measured->bins[39].pass && emptied->aTicks && emptied->aFingerprint,
             "RESET keeps V's comparison, the range strips and the fingerprint");
    feed (40);
    require (wait ([] (const auto& state) { return state.aKirin && state.aKirin->frames == 1; }), "A's window starts again from the next sound");
    // 観測が遅れて受け口に押す前の塊が残っていても、RESET の後の A の線には入らない。範囲の帯は続く。
    const auto ticksBefore = observation.snapshot()->aTicks->size();
    blockBinding = true;
    hypha::tests::reference_control::await ([&] { return entered.load(); });
    require (entered, "the observation thread is held behind the queue");
    for (int bin = 41; bin < 44; ++bin)
    {
        for (int c = 0; c < 2; ++c) input.copyFrom (c, 0, fixture.audio, c, bin * 4800, 4800);
        enqueueInput (input, 24000 + bin * 4800, true);
    }
    observation.resetAWindow();
    blockBinding = false; entered = false;
    hypha::tests::reference_control::await ([&] { return ! (observation.pendingInput()); });
    require (wait ([&] (const auto& state) { return state.aTicks && state.aTicks->size() >= ticksBefore + 3; }), "the range strips keep the held-back blocks");
    require (wait ([] (const auto& state) { return ! state.aKirin; }), "the blocks from before RESET never reach A's window");
    feed (44);
    require (wait ([] (const auto& state) { return state.aKirin && state.aKirin->frames == 1; }), "the first block after RESET starts A's window");
    { const std::lock_guard<std::mutex> lock (mapLock); map.aDisplayWindowBlocks = 100; }
    { const std::lock_guard<std::mutex> lock (mapLock); map.key = "verified-map-2"; }
    require (wait ([&] (const auto& state) { return state.binding.key == "verified-map-2" && state.pass != measured->pass
                                                    && state.bins[39].pass == 0; }),
             "changing what is measured rebuilds the comparison");
    { const std::lock_guard<std::mutex> lock (mapLock); map.key = "verified-map-1"; map.gainDb = 0.0; map.matched = false; }
    feed (60); feed (61);
    require (wait ([] (const auto& state) { return state.bins[61].pass == state.pass; }), "seek publishes a new pass");
    auto sought = observation.snapshot();
    require (sought->bins[10].pass != sought->pass && std::isnan (sought->bins[61].a.short_lufs), "history is distinct and windows do not cross a seek");
    std::vector<double> routing;
    std::array<float,9600> routePcm{};
    for(int c=0;c<2;++c) for(int f=0;f<4800;++f) routePcm[size_t(f*2+c)]=input.getSample(c,f);
    for(int sample=0;sample<40;++sample)
    {
        hypha::tests::reference_control::await ([&] { return ! (observation.pendingInput()); });
        require(!observation.pendingInput(),"routing benchmark starts with queue capacity");
        const auto start=juce::Time::getMillisecondCounterHiRes(),epoch=double(observation.inputGeneration());
        for(int offset=0;offset<4800;offset+=256) observation.enqueue(routePcm.data()+size_t(offset*2),std::min(256,4800-offset),2,24000+offset,std::uint64_t(epoch),1);
        routing.push_back(juce::Time::getMillisecondCounterHiRes()-start);
    }
    std::sort(routing.begin(),routing.end());
    std::cout<<"Shared routing p95 per 100ms="<<routing[38]<<" ms; queue="
        <<ref::VisualObservation::inputQueueBytes()<<" bytes\n";
    // 時間（機械の負荷で揺れる）ではなく数で確かめる：受け口に空きがあれば、どの塊も落とさずに渡す。
    require(observation.droppedBlocks()==0,"routing never drops a block while the queue has room");
    require(ref::VisualObservation::inputQueueBytes()<=1024*1024,"the bounded display queue fits 1 MiB");
    blockBinding = true;
    hypha::tests::reference_control::await ([&] { return ! (!entered); });
    require (entered, "simulate stalled non-RT source preparation");
    {
        // A の受け渡し（AInputRelay、2026-10-04 に取り込みの部品から移した）：B の準備が止まっていても、Audio Thread で
        // 確保せずに観測の受け口へ渡す。受け口が満ちても止まらない（満ちた分は不連続として数える）。
        ref::AInputRelay relay;
        for (int i = 0; i < 40; ++i)
        {
            for (int c = 0; c < 2; ++c) input.copyFrom (c, 0, fixture.audio, c, i * 4800, 4800);
            beginReferenceRtProbe();
            relay.observe (observation, input, 24000 + i * 4800, true, true, true, 1, {}, true, true);
            require (endReferenceRtProbe() == 0, "stalled B never introduces RT allocation in A's relay");
        }
    }
    beginReferenceRtProbe();
    for (int i=0; i<100; ++i) enqueueInput (input, 24000 + i*4800, true);
    require (endReferenceRtProbe() == 0, "a full display queue stays bounded without RT allocation");
    audition.reset();
    const auto before = juce::Time::getMillisecondCounterHiRes(); observation.pauseAdmission();
    // The source stays blocked until after this line, so a wait could not end within the limit.
    require (juce::Time::getMillisecondCounterHiRes()-before < 5000, "admission release never waits behind blocked source work");
    require(!kirin_reference_visual_admission_set(releasedOwner,true),"retiring source job still owns its physical slot after demand cancellation");
    observation.resumeObservation(); observation.setPresented (false); blockBinding = false;
    bool retired=false; hypha::tests::reference_control::await ([&] { retired=kirin_reference_visual_admission_set(releasedOwner,true); return retired; });
    require(retired,"physical slot becomes available only after the delayed job returns");
    audition.reset();
    for (auto& owner : externalOwners) owner.reset();
    // The display converter is the very same implementation used by audible pages.
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    reference_visual_parity::verify (*reader);
    reference_visual_parity::verifyOtherSources (root);
    // Compare the two converters with an explicitly prepared, deterministic page.
    ref::AudioPages pages { ref::AudioPages::ServiceMode::manual };
    source->sourceKind = "work_version";
    require (pages.open (*source, 44100, 2, true).isEmpty(), "non-integer rate audition source");
    pages.request (1777); pages.service();
    juce::AudioBuffer<float> audible (2,128), display, scratch;
    require (pages.render (audible, 1777, 1.0f), "audible resampled B pages ready");
    require (ref::readReferenceVisualAudio (*reader,1777,128,44100,2,display,scratch), "converted display data");
    for (int c=0;c<2;++c) for (int i=0;i<128;++i)
        require (std::memcmp (audible.getReadPointer (c,i), display.getReadPointer (c,i), sizeof(float)) == 0, "display PCM equals audition PCM at non-integer phase");
    observation.setPresented (true);
    require (wait ([] (const auto& state) { return state.observing; }), "reopen can reacquire after handoff");
    auto& revisions = ref::revision_detail::service();
    const auto probeSource = [&] {
        require (revisions.waitForIdle (std::chrono::seconds (30)), "previous source check completes");
        revisions.advanceMonitorForTest (*source);
        ref::RuntimeV2SourceRepository (root).verifySourceRevision (*source);
        require (revisions.waitForCompletion (*source, std::chrono::seconds (30)), "source bytes check completes");
    };
    require (wait ([] (const auto& state) { return state.binding.aligned && state.observing && state.pairedObserving; }),
             "paired observation is ready before metadata changes");
    const auto metadataPass = observation.snapshot()->pass;
    require (file.setLastModificationTime (juce::Time::getCurrentTime()+juce::RelativeTime::seconds (5)), "source revision change fixture");
    probeSource();
    require (observation.snapshot()->pass == metadataPass && observation.snapshot()->pairedObserving,
             "unchanged bytes preserve the measured comparison across metadata changes");
    juce::MemoryBlock originalBytes;
    require (file.loadFileAsData (originalBytes), "preserve the actual visual fixture bytes");
    auto alteredBytes = originalBytes;
    static_cast<char*> (alteredBytes.getData())[alteredBytes.getSize()-1] ^= 1;
    const auto overwriteSource = [&] (const juce::MemoryBlock& bytes) {
        juce::FileOutputStream output (file);
        require (output.openedOk() && output.setPosition (0) && output.write (bytes.getData(), bytes.getSize()), "overwrite only the visual fixture in place");
        output.flush(); require (output.getStatus().wasOk(), "visual fixture overwrite completes");
    };
    overwriteSource (alteredBytes); probeSource();
    require (wait ([] (const auto& state) {
        return !state.binding.aligned && state.observing && !state.pairedObserving;
    }), "changed B bytes disable paired observation while A keeps being observed");
    overwriteSource (originalBytes); probeSource();
    require (wait ([] (const auto& state) { return state.binding.aligned && state.observing && state.pairedObserving; }),
             "restored B bytes resume the same paired observation automatically");
    std::int64_t mapped = 0;
    auto preroll = map; preroll.hostAnchor = -24000;
    require (preroll.mapPosition (-24000,mapped) && mapped == 0, "negative host preroll can map to source frame zero");
    require (!preroll.mapPosition (std::numeric_limits<std::int64_t>::max(),mapped), "extreme host positions fail closed without signed overflow");
    ref::VisualTimeline grid; grid.binding = map; grid.binding.hostRate = 44100; grid.hop = 4800;
    require (grid.boundary (1999) == 1999LL*4410 && grid.boundary (1) == 4410, "rational bin mapping never accumulates rounding error");
    grid.hop = 4096;
    require (grid.boundary (1) == 3764 && ref::VisualTimeline::outputSample (7,48000,44100)==7, "fractional boundaries and final frames match the audible ceil convention");
    std::cout << "Reference visual: coverage, gain/window contract, RT copy, 2 slots, release and resampler parity passed\n";
}

void testReferenceVisualIntegration (ref::ReferenceComparisonController&, const juce::AudioBuffer<float>&);
void testReferenceVisualIntegration (ref::ReferenceComparisonController& controller, const juce::AudioBuffer<float>& song)
{
    controller.setPresented (true);
    // Allow the visible, calibrated Version binding to publish before the first callback.
    bool observing=false; hypha::tests::reference_control::await ([&] {
        const auto state=controller.snapshot(); observing=state.visualTimeline
            && state.visualTimeline->observing && state.visualTimeline->pairedObserving;
        return observing;
    }, "whole-song paired observation must publish after calibration");
    require(observing,"whole-song comparison is observing before the synthetic host runs");
    for (int position=0; position+4800<=song.getNumSamples(); position+=4800)
    {
        juce::AudioBuffer<float> block (2,4800);
        for (int c=0;c<2;++c) block.copyFrom (c,0,song,c,position,4800);
        controller.observeTransport (position,true,true);
        beginReferenceRtProbe();
        controller.observeAInput (block,position,true,true,true);
        const bool rendered = controller.renderSelectedB (block,position,true,true,true);
        require (endReferenceRtProbe()==0 && !rendered, "whole-song display adds no RT heap operations or implicit B switch");
        const auto index=size_t(position/4800);
        bool consumed=false; hypha::tests::reference_control::await ([&] {
            const auto state=controller.snapshot(); consumed=state.visualTimeline
                && index<state.visualTimeline->bins.size() && state.visualTimeline->bins[index].pass!=0;
            return consumed;
        }, "a confirmed whole-song bin must be consumed");
        require(consumed,"synthetic host waits for the whole-song comparison worker");
    }
    size_t covered = 0;
    hypha::tests::reference_control::await ([&] {
        const auto state = controller.snapshot(); covered = 0;
        if (state.visualTimeline) for (const auto& bin : state.visualTimeline->bins) if (bin.pass) ++covered;
        return covered >= 75;
    });
    std::cout << "Reference complete runtime observed " << covered << " / 80 waveform bins\n";
    require (covered >= 75, "verified library and live A feed the complete comparison view");
    // 図の A の窓を替えても、MATCH・追従の窓は変わらない。B・C は別に覚え、V には効かない。
    const auto viewed = controller.snapshot().comparisonSlot;
    const auto windowOfA = [&] (int blocks)
    {
        bool reached = false;
        hypha::tests::reference_control::await ([&] {
            const auto state = controller.snapshot();
            reached = state.visualTimeline && state.visualTimeline->aKirin && state.visualTimeline->aKirin->wantedFrames == blocks;
            return reached;
        }, "the A window must reach the display");
        return reached;
    };
    const auto matchWindows = [&] { return std::array { controller.liveWindowBlocks (1), controller.liveWindowBlocks (2), controller.liveWindowBlocks (3) }; };
    const auto before = matchWindows();
    const auto target = [&] { return controller.snapshot().aWindowTarget; };
    require (controller.selectVisualSlot (2) && controller.selectAWindow (target(), ref::AWindowChoice::seconds3) && windowOfA (30), "C's window reaches the A line");
    const auto openedOnC = target();
    require (controller.selectVisualSlot (3) && windowOfA (100), "B keeps its own window");
    // 開いたまま役が替わったリストの回答は、どちらの役も替えない。RESET も同じ。
    require (! controller.selectAWindow (openedOnC, ref::AWindowChoice::all) && ! controller.resetAWindow (openedOnC), "an answer from before the role changed is dropped");
    require (controller.savedSettings().aWindows.check == ref::AWindowChoice::seconds3 && windowOfA (100), "the dropped answer changed nothing");
    require (controller.selectAWindow (target(), ref::AWindowChoice::all) && windowOfA (ref::aWindowMaximumBlocks), "B's window reaches the A line");
    for (const int seconds : { 3, 47, 600 })
        require (controller.selectAWindow (target(), ref::AWindowChoice::custom, seconds) && windowOfA (seconds * 10),
                 "custom seconds reach the observation thread's real A window");
    for (const int invalid : { -1, 0, 2, 601, 2147483647 })
        require (! controller.selectAWindow (target(), ref::AWindowChoice::custom, invalid) && windowOfA (6000),
                 "invalid custom seconds leave the running window alone");
    require (! controller.selectAWindow (openedOnC, ref::AWindowChoice::custom, 45), "stale custom seconds keep their role guard");
    require (controller.selectAWindow (target(), ref::AWindowChoice::all), "restore the quick ALL choice");
    require (matchWindows() == before, "the A window leaves the MATCH and tracking windows alone");
    require (! controller.selectAWindow ({ 1, target().epoch }, ref::AWindowChoice::all), "V has no A window");
    const auto saved = controller.savedSettings().aWindows;
    require (saved.check == ref::AWindowChoice::seconds3 && saved.reference == ref::AWindowChoice::all, "each role saves its window");
    juce::XmlElement stateXml ("State");
    controller.savedSettings().write (stateXml);
    const auto restored = ref::ReferenceComparisonSettings::read (stateXml).aWindows;
    require (restored.check == saved.check && restored.reference == saved.reference, "the windows round trip through the project state");
    controller.selectAWindow (target(), ref::AWindowChoice::seconds10);
    controller.selectVisualSlot (2);
    controller.selectAWindow (target(), ref::AWindowChoice::cue);
    require (controller.resetAWindow (target()), "RESET takes the current target");
    bool emptied = false;
    hypha::tests::reference_control::await ([&] {
        const auto state = controller.snapshot();
        emptied = state.visualTimeline && ! state.visualTimeline->aKirin;
        return emptied;
    }, "RESET must reach the display");
    require (emptied, "RESET drops A's window through the observation thread");
    controller.selectVisualSlot (viewed);
}
