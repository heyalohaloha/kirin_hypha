#include "FiniteComparison.h"
#include "ProductTestClock.h"
#include "FixtureAudioProgress.h"
#include "../src/PluginProcessor.h"
#include "ReferenceValidationStorageSandbox.h"
#include "LiveTimingFixtureAccess.h"
#include "LiveCompareEndMatchTest.h"
#include "LiveRestoreSelectionOrderTest.h"
#include "kirin_hypha_reference_ffi.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <thread>
#include "TestProcessorStorage.h"
static void require (bool ok, const char* message)
{
    if (! ok) { std::cerr << "Live lifecycle: " << message << '\n'; std::exit (EXIT_FAILURE); }
}
#include "LocalBlindSignalFixture.h"
#if JUCE_MAC
void initialiseBlindProductHostApplication();
#endif

namespace
{
using Processor = KirinHyphaProcessorBase;
using namespace hypha::live_compare;
using Steady = std::chrono::steady_clock;
using Clock = hypha::tests::LifecycleClock;
using hypha::tests::shouldRequestSecond;

// Real processors/FFI/ring with disposable storage, no DAW or hardware. Block message service
// during restore and the first following audio callback to prove independent RT revocation.
class Lifecycle final : private juce::Timer
{
public:
    Lifecycle (std::vector<float> input, std::string scenario)
        : signal (std::move (input)), mode (std::move (scenario))
    {
        for (auto role : { Processor::Role::Pre, Processor::Role::Post })
        {
            juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
            auto instance = std::make_unique<Processor> (role);
            auto layout = instance->getBusesLayout();
            layout.inputBuses.set (0, juce::AudioChannelSet::stereo());
            layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
            require (instance->setBusesLayout (layout), "stereo layout");
            instance->setMeterContextPreference (hypha::meter_context::MeterContext::twoMix, false);
            instance->setPlayHead (&clock);
            hypha::tests::prepareFixtureProcessor (*instance, 48000, frames);
            (role == Processor::Role::Pre ? pre : post) = std::move (instance);
        }
        audio = std::thread ([this] { processAudio(); });
        startTimer (20);
    }
    ~Lifecycle() override { stopTimer(); running.store (false); audioProgress.changed(); audio.join(); if (editor) post->editorBeingDeleted (editor.get()); }
    bool passed = false;
    bool staleChecked = false, toggled = false, lastSideChecked = false, capChecked = false, preToggled = false;
    float matchedPost = 1.0f;
    int stoppedAt = 0;

private:
    template <typename Predicate> void waitWithoutMessageService (Predicate&& ready, int timeoutMs = 350)
    {
        const auto deadline = Steady::now() + std::chrono::milliseconds (timeoutMs);
        const auto before = blocks.load();
        if (audioProgress.waitUntil (deadline, ready)) return;
        std::cerr << "Fixture handoff: stage=" << stage << " advanced blocks=" << blocks.load() - before << '\n';
        require (false, "audio handoff deadline");
    }
    void resumeFixture() { pause.store (false); audioProgress.changed(); }
    #include "LiveCompareLifecycleHelpers.h"
    void lowerPost (double db)
    {
        MatchResult measured;
        measured.failure = MatchFailure::none;
        measured.measuredDb = db;
        measured.prePeakDbtp = -1.0;
        measured.postPeakDbtp = -4.0;
        measured.ceilingDbtp = -1.0;
        require (post->applyLiveCompareMatch (planMatch (measured, 0.0), MatchChoice::lowerPost), "explicit attenuation accepted");
        held = static_cast<float> (std::pow (10.0, -db / 20.0));
        MatchPlan oldBasis;
        require (post->applyLiveCompareMatch (oldBasis, MatchChoice::basis).failure == MatchFailure::stale,
                 "an older unity-basis plan cannot raise the newly approved POST level");
    }
    void endWithoutMessageService()
    {
        post->finishLiveCompare();
        require (! post->liveCompareStatus().active, "END immediately closes the logical session");
        // Do not pump messages: audio receipt must not revive the old session before retirement.
        // PRE fades out first, then POST rises over up to 0.5 s, in host-sized callbacks.
        waitWithoutMessageService ([this] { return ! post->liveCompareStatus().finishing; }, 3500);
        require (! post->liveCompareStatus().active, "audio receipt cannot reopen the closed session");
        post->selectLiveComparePre (true);
        require (! post->liveCompareStatus().preSelected, "stale PRE selection rejected before message cleanup");
        require (post->liveCompareNeedsService(), "completed audio still schedules ring retirement");
        expectedPost.store (1.0f);
        verifyPost.store (true);
        const auto before = blocks.load();
        waitWithoutMessageService ([&] { return blocks.load() > before + 1; }, 700);
        require (postErrors.load() == 0, "closed session stays unity POST before message cleanup");
        verifyPost.store (false);
    }
    void timerCallback() override
    {
        if (Steady::now() - began >= std::chrono::seconds (mode == "restore-matched-listen" ? 55 : 45))
        {
            std::cerr << "Live lifecycle timeout stage=" << stage << " blocks=" << blocks.load()
                      << " pre=" << post->liveCompareStatus().preAudible << " ready=" << post->liveCompareStatus().matchReady << '\n';
            if (mode == "restore-invalid")
                std::cerr << "Restore readiness: blind_stage=" << restoreReadyMark.stage << " reason="
                          << restoreReadyMark.reason << " observation=" << restoreReadyMark.observation
                          << " played_bits=" << restoreReadyMark.played << '\n';
        }
        require (Steady::now() - began < std::chrono::seconds (mode == "restore-matched-listen" ? 55 : 45), "scenario timed out");
        switch (stage)
        {
            case 0:
            {
                if (! hypha::tests::fixtureStorageReady (*pre) || ! hypha::tests::fixtureStorageReady (*post)) break;
                if (! preview) preview = post->createPairPreview();
                if (! demanded)
                {
                    if (! hypha::pair_preview::request (preview)) break;
                    demanded = true;
                    requestedAt = Steady::now();
                }
                KirinPairPreviewValue value {};
                if (! kirin_hypha_pair_preview_poll (preview.get(), &value)) break;
                if (! value.complete || ! value.has_single)
                {
                    if (Steady::now() - requestedAt > std::chrono::milliseconds (1050)
                        && hypha::pair_preview::request (preview)) requestedAt = Steady::now();
                    break;
                }
                require (post->setPairCandidate (pre->instanceId(), {}), "discovered pair selected");
                preview.reset();
                stage = 1;
                break;
            }
            case 1:
                if (post->pairStatus() != KIRIN_PAIR_STATUS_PAIRED) break;
                playing.store (true);
                stage = 2;
                break;
            case 2:
                if (! post->isPlaying() || ! post->heartbeatLive()) break;
                if (mode == "close-fade")
                {
                    require (post->startLiveCompare() == StartResult::started, "named fade fixture starts");
                    post->selectLiveComparePre (true); stage = 9; break;
                }
                if (mode == "held" && ! staleChecked)
                {   // A waiting LISTEN keeps the ticket of its press: a restore of the same state after the
                    // editor checked it refuses the start under the pair lock; a new press then starts.
                    const auto pressed = post->restoreOrPairTicket();
                    juce::MemoryBlock same;
                    require(!post->wholeMatchPreferred(), "MATCH span is LAST 4 s by default");
                    post->setWholeMatchPreferred(true);
                    post->getStateInformation (same);
                    post->setWholeMatchPreferred(false);
                    post->setStateInformation (same.getData(), static_cast<int> (same.getSize()));
                    require(post->wholeMatchPreferred() && !post->liveCompareStatus().active,
                        "project restore keeps ALL PLAYED preference without starting LISTEN");
                    post->setWholeMatchPreferred(false);
                    require (post->startLiveCompare (pressed) != StartResult::started && ! post->liveCompareStatus().active,
                             "a LISTEN press from before a restore of the same state does not start");
                    staleChecked = true;
                    break;
                }
                if (mode == "held" || mode == "finishing" || mode == "out-of-range"
                    || mode == "reuse-held" || mode == "restore-matched-listen")
                {
                    require (post->startLiveCompare() == StartResult::started, "named session starts");
                    // LISTEN が POST を使っているあいだ、Reference は A を下げない（POST を二重に下げない）。B・C・V は取って代わる。
                    const auto lowering = post->outputDecision (hypha::output_owner::Activity::lowerA);
                    require (lowering.refused() && lowering.reason == hypha::output_owner::Reason::liveComparison
                                 && ! post->outputDecision (hypha::output_owner::Activity::audition).refused(),
                             "LISTEN refuses a Reference A lowering and yields to an audition");
                    lowerPost (mode == "reuse-held" || mode == "restore-matched-listen" ? 8.0 : 20.0);
                    stage = 3;
                }
                else
                {
                    require (post->beginLiveBlind() == StartResult::started, "direct Blind starts");
                    if (mode == "restore-preparing") { restore(); stage = 6; }
                    else stage = 4;
                }
                break;
            case 3:
                if (std::abs (post->liveCompareStatus().postActual - held) > 0.0f) break;
                if (mode == "held")
                {
                    post->closeLiveBlind();
                    require (post->liveCompareAdmission (false) == StartResult::returnRequired
                        && post->liveCompareAdmission (true) == StartResult::returnRequired, "all new entries require RETURN");
                    require (post->startLiveCompare() == StartResult::returnRequired
                        && post->beginLiveBlind() == StartResult::returnRequired, "held gate cannot be bypassed through API");
                    // 保持中は、ほかの試聴も Reference の下げも始めない（INV-LC14）。
                    for (auto activity : { hypha::output_owner::Activity::audition, hypha::output_owner::Activity::lowerA,
                                           hypha::output_owner::Activity::versionBlind, hypha::output_owner::Activity::localBlind })
                        require (post->outputDecision (activity).refused(), "a held POST attenuation keeps every other comparison waiting");
                    restore(); stage = 6;
                }
                else if (mode == "finishing") { restore (true); stage = 8; }
                else if (mode == "out-of-range")
                {
                    post->setLiveCompareGain (1.0f); // only MATCH lost, session approval still valid
                    require (post->beginLiveBlind() == StartResult::started, "same-session preparation remains allowed");
                    stage = 4;
                }
                else
                {
                    const auto measured = post->measureLiveCompare();
                    if (! measured.ok()) break;
                    if (mode == "restore-matched-listen")
                    {
                        editor.reset (dynamic_cast<KirinHyphaEditor*> (post->createEditorIfNeeded()));
                        require (editor != nullptr, "shipping editor for AUTO");
                        end_match_test::apply (*editor, planMatch (measured, -8.0));
                        require (post->liveCompareStatus().matched, "editor applies the same-session MATCH");
                    }
                    else require (post->applyLiveCompareMatch (planMatch (measured, -8.0), MatchChoice::basis), "full same-session MATCH");
                    stage = 5;
                }
                break;
            case 5:
                if (! post->liveCompareStatus().matchReady) break;
                if (mode == "restore-matched-listen" && ! toggled)
                {   // MATCH on/off (INV-LC13): off returns PRE and POST to their levels when LISTEN began.
                    const auto on = post->liveCompareStatus();
                    matchedGain = on.gain; matchedPost = on.postTarget;
                    end_match_test::enableAuto (*editor);
                    require (end_match_test::autoOn (*editor, {}) && matchedPost < 1.0f, "AUTO enabled before MATCH off");
                    end_match_test::toggle (*editor);
                    const auto off = post->liveCompareStatus();
                    require (off.matchOff && off.gain == 1.0f && off.postTarget == 1.0f && ! off.matched && ! off.matchHeld
                        && ! off.matchReady, "MATCH off: PRE at its own level, POST back, nothing for BLIND to reuse");
                    require (! post->setLiveCompareMatchOn (false).turned, "a second off changes nothing");
                    toggled = true; stage = 10;
                    break;
                }
                if (mode == "restore-matched-listen")
                {
                    post->selectLiveComparePre (true);
                    stage = 7;
                    break;
                }
                matchedGain = post->liveCompareStatus().gain;
                require (post->beginLiveBlind() == StartResult::started, "MATCH to Blind carries same-session approval");
                stage = 4;
                break;
            case 7:
                if (! post->liveCompareStatus().preAudible) break;
                if (mode == "restore-matched-listen" && ! preToggled)
                {   // A gain write in progress keeps PRE: the block uses the last whole tuple, never POST.
                    pause.store (true); waitWithoutMessageService ([this] { return paused.load(); });
                    const auto playsPre = [this] (const char* why)
                    {
                        const auto first = firstPreDone.load(); checkFirstPre.store (true);
                        const auto before = blocks.load();
                        resumeFixture(); waitWithoutMessageService ([&] { return firstPreDone.load() > first; }, 1000);
                        require (firstPreErrors.load() == 0, "the first callback stays PRE throughout, without a POST step");
                        waitWithoutMessageService ([&] { return blocks.load() > before + 3; }, 1000);
                        require (ratio.load() > 0.0f && post->liveCompareStatus().preAudible, why);
                    };
                    { GainUpdate hold (LiveTimingFixtureAccess::gainRevision (*post)); require (static_cast<bool> (hold), "lease held");
                      playsPre ("PRE keeps playing while a gain write holds the revision"); }
                    pause.store (true); waitWithoutMessageService ([this] { return paused.load(); });
                    require (post->setLiveCompareMatchOn (false).turned, "MATCH turns off while PRE sounds");
                    playsPre ("PRE stays audible on the first callback after MATCH off");
                    pause.store (true); waitWithoutMessageService ([this] { return paused.load(); });
                    require (post->setLiveCompareMatchOn (true).turned, "MATCH turns on while PRE sounds");
                    playsPre ("PRE stays audible on the first callback after MATCH on");
                    preToggled = true; stage = 12;
                    break;
                }
                restore(); stage = 6;
                break;
            case 12:
                if (post->liveCompareStatus().postActual > matchedPost || ! post->liveCompareStatus().matchReady) break;
                restore(); stage = 6;
                break;
            case 4:
            {
                post->serviceLiveBlind();
                const auto status = post->liveBlindStatus();
                if (mode == "restore-invalid")
                    restoreReadyMark = { static_cast<int> (status.stage), static_cast<int> (status.reason),
                                         static_cast<int> (status.observation), static_cast<int> (status.trial.played) };
                if (mode == "restore-approval")
                {
                    // A limited master: BLIND lowers POST at once (no approval stage) and a restore
                    // then holds that attenuation like any other.
                    require (status.stage != BlindStage::approval, "BLIND never waits for a POST-lowering approval");
                    if (post->liveCompareStatus().postActual >= 1.0f) break;
                    restore(); stage = 6; break;
                }
                if (mode == "out-of-range")
                {
                    if (status.stage != BlindStage::failed) break;
                    require (status.waiting == MatchFailure::outOfRange, "final -26.021 dB returns Out of Range");
                    require (! post->liveCompareStatus().active, "the compare is inactive after that terminal refusal");
                    require (std::abs (post->liveCompareStatus().postActual - held) <= 0.0f, "failed plan preserves attenuation");
                    checkedAt = Steady::now(); stage = 6; break;
                }
                if (status.stage != BlindStage::active) break;
                if (mode == "reuse-held")
                {
                    require (std::abs (post->liveCompareStatus().gain - matchedGain) <= 0.0f
                        && std::abs (post->liveCompareStatus().postActual - held) <= 0.0f,
                             "same-session gains reused unchanged");
                    endWithoutMessageService(); stage = 8; break;
                }
                if (shouldRequestSecond (status.trial))
                    require (post->selectLiveBlind (2), "second source selected once");
                if (status.trial.played != 3 || status.trial.audible != status.trial.selected) break;
                // Choose audible PRE by fixture PCM sign, never by information exposed to users.
                if (ratio.load() < 0.0f && status.trial.selected == 2 && restorePreRequestAt < 0)
                {
                    restorePreRequestAt = blocks.load();
                    require (post->selectLiveBlind (1), "select PRE before restore once");
                    break;
                }
                if (blocks.load() <= restorePreRequestAt || ratio.load() <= 0.0f) break;
                restore(); stage = 6;
                break;
            }
            case 6:
                if (Steady::now() - checkedAt < std::chrono::milliseconds (500)) break;
                require (! post->liveCompareStatus().active && ! post->revealLiveBlind(), "old trial never resumes after service");
                require (std::abs (post->liveCompareStatus().postActual - held) <= 0.0f
                    && postErrors.load() == 0, "held output stays unchanged");
                verifyPost.store (false);
                post->finishLiveCompare(); stage = 8;
                break;
            case 8:
                post->serviceLiveCompare();
                if (post->liveCompareStatus().finishing) break;
                require (post->liveCompareStatus().postActual == 1.0f && ! post->liveCompareStatus().active, "END confirmed at unity");
                if (mode == "restore-matched-listen" && ! lastSideChecked)
                {   // PRE was chosen before the restore: the project keeps it, and only a LISTEN press uses it.
                    require (post->startLiveCompare (std::nullopt, true) == StartResult::started
                        && post->liveCompareStatus().preSelected, "the next LISTEN starts on PRE, the side last chosen");
                    post->finishLiveCompare(); lastSideChecked = true;
                    break;
                }
                require (post->beginLiveBlind() == StartResult::started, "new explicit session starts after RETURN");
                require (! post->liveCompareStatus().preSelected, "BLIND does not start on LISTEN's side");
                post->closeLiveBlind();
                std::cout << "Live lifecycle: PASS " << mode << " postErrors=" << postErrors.load() << '\n';
                passed = true;
                stopTimer();
                juce::MessageManager::getInstance()->stopDispatchLoop();
                break;
            case 9:
                if (post->liveCompareStatus().preAudible && ratio.load() > 0.99f) closeWithFade();
                break;
            case 10: // POST rises back within half a second; then playback stops and starts again while off
                if (post->liveCompareStatus().postActual >= 1.0f) { playing.store (false); stoppedAt = blocks.load(); stage = 13; }
                break;
            case 13:
                if (blocks.load() >= stoppedAt + 20) { playing.store (true); stage = 14; }
                break;
            case 14: // timing is back: MATCH on restores the same match for this playback, so AUTO can resume
                if (post->liveCompareStatus().verdict != Verdict::accepted) break;
                end_match_test::toggle (*editor);
                require (! post->liveCompareStatus().matchOff && post->liveCompareStatus().gain == matchedGain
                    && post->liveCompareStatus().postTarget == matchedPost, "MATCH on: the same gain and lowered POST");
                require (end_match_test::autoOn (*editor, {}), "AUTO remains enabled after replay and MATCH on");
                chainGain.store (0.9f); stoppedAt = blocks.load();
                stage = 11;
                break;
            case 11:
                if (blocks.load() < stoppedAt + 26 || post->liveCompareStatus().postActual > matchedPost
                    || ! post->liveCompareStatus().matchReady) break;
                end_match_test::follow (*editor, post->liveCompareStatus());
                if (std::abs (post->liveCompareStatus().gain - matchedGain) < 0.01f) break;
                require (end_match_test::autoOn (*editor, {}), "AUTO actually moves PRE after replay and MATCH on");
                matchedGain = post->liveCompareStatus().gain;
                if (! capChecked)
                {   // MATCH on checks a kept boost against PRE's true peak now: capped at the ceiling, told as TP LIMIT.
                    auto& memory = LiveTimingFixtureAccess::matchMemory (*post);
                    require (post->setLiveCompareMatchOn (false).turned, "MATCH turns off before the ceiling check");
                    keptMatch = memory; memory.pre = 2.0f; memory.ceiling = std::pow (10.0f, -1.0f / 20.0f); memory.limited = false;
                    post->selectLiveComparePre (true);
                    intersample.store (true); stoppedAt = blocks.load(); stage = 15; break;
                }
                stage = 5; // the same MATCH is ready again: continue with PRE
                break;
            #include "LiveComparePeakCases.h"
            case 16:
                if (blocks.load() >= stoppedAt + 26) stage = 5;
                break;
            default: break;
        }
    }
    float processed (float input) const
    { return mode == "restore-approval" ? -std::max (-0.8f, std::min (0.8f, input * 8.0f)) : input * -chainGain.load(); }
    void processAudio()
    {
        hypha::tests::ProductTestClock wallClock;
        juce::AudioBuffer<float> buffer (2, frames);
        juce::MidiBuffer midi;
        auto next = Steady::now();
        while (running.load())
        {
            if (pause.load())
            {
                paused.store (true);
                audioProgress.changed();
                audioProgress.wait ([&] { return ! pause.load() || ! running.load(); });
                next = Steady::now(); continue;
            }
            paused.store (false);
            clock.playing = playing.load();
            for (int c = 0; c < 2; ++c)
                for (int f = 0; f < frames; ++f)
                    buffer.setSample (c, f, intersample.load() ? (((clock.position + f) % 4 < 2) ? 0.44615422f : -0.44615422f)
                                                              : inputScale.load() * signal[static_cast<std::size_t> (clock.position + f) % signal.size()]);
            pre->processBlock (buffer, midi);
            for (int c = 0; c < 2; ++c)
                for (int f = 0; f < frames; ++f) buffer.setSample (c, f, processed (buffer.getSample (c, f)));
            post->processBlock (buffer, midi);
            inspectAuditionBlock (buffer);
            if (verifyClose.exchange (false))
            {
                const auto first = signal[static_cast<std::size_t> (clock.position + 7) % signal.size()];
                const auto last = signal[static_cast<std::size_t> (clock.position + frames - 1) % signal.size()];
                if (! hypha::tests::finiteNear (buffer.getSample (0, 7), first, 0.03f)
                    || ! hypha::tests::finiteNear (buffer.getSample (0, frames - 1), processed (last), 1.0e-6f)) ++fadeErrors;
                ++fadeChecks;
            }
            if (verifyPost.load())
                for (int c = 0; c < 2; ++c)
                    for (int f = 0; f < frames; ++f)
                    {
                        const auto input = signal[static_cast<std::size_t> (clock.position + f) % signal.size()];
                        if (! hypha::tests::finiteNear (buffer.getSample (c, f), processed (input) * expectedPost.load(), 1.0e-6f))
                            postErrors.fetch_add (1);
                    }
            ratio.store (buffer.getSample (0, frames - 1)
                / signal[static_cast<std::size_t> (clock.position + frames - 1) % signal.size()]);
            if (clock.playing) clock.position += frames;  clock.engine.advance (frames);
            blocks.fetch_add (1);
            audioProgress.changed();
            next += std::chrono::nanoseconds (static_cast<long long> (frames) * 1'000'000'000 / 48000);
            wallClock.advanceBlock (frames, 48000);
            std::this_thread::sleep_until (next);
        }
    }
    static constexpr int frames = 8192;
    static constexpr int rampBlockCount = 18;
    std::vector<float> rampSamples = std::vector<float> (frames * rampBlockCount * 2);
    std::vector<float> signal;
    std::string mode;
    Clock clock;
    std::unique_ptr<Processor> pre, post;
    std::unique_ptr<KirinHyphaEditor> editor;
    ProcessorState::MatchMemory keptMatch;
    std::thread audio;
    hypha::tests::FixtureAudioProgress audioProgress;
    hypha::pair_preview::Ticket preview;
    std::atomic<bool> running { true }, playing { false }, pause { false }, paused { false }, verifyPost { false };
    std::atomic<int> blocks { 0 }, postErrors { 0 };
    std::atomic<bool> verifyClose { false };
    std::atomic<int> fadeChecks { 0 }, fadeErrors { 0 };
    std::atomic<float> ratio { 0.0f }, expectedPost { 1.0f };
    std::atomic<float> chainGain { 0.5f };
    std::atomic<bool> intersample { false };
    std::atomic<bool> checkFirstPre { false }, captureRamp { false };
    std::atomic<int> firstPreDone { 0 }, firstPreErrors { 0 }, rampBlocks { 0 }, rampPreErrors { 0 };
    std::atomic<float> inputScale { 1.0f };
    Steady::time_point began = Steady::now(), requestedAt, checkedAt;
    int stage = 0, restorePreRequestAt = -1;
    bool demanded = false;
    float held = 1.0f, matchedGain = 1.0f, retainedCap = 1.0f;
};
}

int main (int argc, char** argv)
{
    require (argc == 3, "usage: lifecycle S-1.wav scenario");
    if (std::string (argv[2]) == "restore-active") hypha::tests::verifyRestoreSelectionOrder (require);
    auto signal = readFixture (argv[1]);
    ReferenceValidationStorageSandbox sandbox;
    // macOS JUCE resolves the home without HOME; keep PRE display files out of the real Kirin OS.
    hypha::pre_display::Controller::placeUnderForTest (sandbox.directory());
   #if JUCE_MAC
    initialiseBlindProductHostApplication();
   #endif
    juce::ScopedJuceInitialiser_GUI init;
    Lifecycle contract (std::move (signal), argv[2]);
    juce::MessageManager::getInstance()->runDispatchLoop();
    return contract.passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
