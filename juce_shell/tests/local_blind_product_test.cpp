#include "FixtureEngineClock.h"
#include "ProductTestClock.h"
#include "../src/PluginProcessor.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaLocalBlindComponent.h"
#include "ReferenceValidationStorageSandbox.h"
#include "TestProcessorStorage.h"
#include "ShortcutTestAccess.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <thread>

static void require (bool ok, const char* message)
{
    if (! ok) { std::cerr << "Blind product: " << message << '\n'; std::exit (EXIT_FAILURE); }
}
#include "LocalBlindSignalFixture.h"
#if JUCE_MAC
void initialiseBlindProductHostApplication();
#endif

namespace
{
using Processor = KirinHyphaProcessorBase;
using Phase = hypha::local_blind::ProductSessionPhase;

juce::Component* find (juce::Component& parent, const juce::String& id)
{
    if (parent.getComponentID() == id) return &parent;
    for (int i = 0; i < parent.getNumChildComponents(); ++i)
        if (auto* child = find (*parent.getChildComponent (i), id)) return child;
    return nullptr;
}

struct Clock final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        if (playing)
        {
            info.setTimeInSamples (position);
            info.setTimeInSeconds (static_cast<double> (position) / 48000.0);
        }
        return engine.name (info), info;
    }
    std::int64_t position = 0; // one audio producer; commands are applied between callbacks
    bool playing = false; hypha::tests::FixtureEngineClock engine;
};

// This uses the real common processor, Rust C ABI, pair discovery, request/PCM transport,
// preparation, editor actions and audio output. It is not evidence of a DAW wrapper's PDC.
class ProductContract final : private juce::Timer
{
public:
    explicit ProductContract (std::vector<float> signalIn, bool trackMono, bool aax)
        : signal (std::move (signalIn)), channelCount (trackMono ? 1 : 2)
    {
        clock.engine.source = aax ? 3 : 1; // the clock the chosen wrapper names
        for (auto role : { Processor::Role::Pre, Processor::Role::Post })
        {
            juce::AudioProcessor::setTypeOfNextNewPlugin (aax ? juce::AudioProcessor::wrapperType_AAX
                                                           : juce::AudioProcessor::wrapperType_VST3);
            auto instance = std::make_unique<Processor> (role);
            auto layout = instance->getBusesLayout();
            const auto channels = trackMono ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
            layout.inputBuses.set (0, channels);
            layout.outputBuses.set (0, channels);
            require (instance->setBusesLayout (layout), "host negotiates the exact mono/stereo input and output");
            instance->setMeterContextPreference (trackMono ? hypha::meter_context::MeterContext::twoMix
                                                          : hypha::meter_context::MeterContext::trackStem, false);
            instance->setScaleModePreference (hypha::meter_context::ScaleMode::focus);
            instance->setPlayHead (&clock);
            instance->setNonRealtime (false);
            hypha::tests::prepareFixtureProcessor (*instance, 48000, blockFrames);
            require (instance->getLatencySamples() == 0, "processor latency stays zero");
            (role == Processor::Role::Pre ? pre : post) = std::move (instance);
        }
        editor.reset (post->createEditorIfNeeded());
        require (editor != nullptr, "real product editor opens");
        editor->setSize (600, 400);
        editor->setVisible (true);
        started = std::chrono::steady_clock::now();
        audio = std::thread ([this] { processAudio(); });
        startTimer (20);
    }
    ~ProductContract() override
    {
        stopTimer();
        running.store (false);
        if (audio.joinable()) audio.join();
        closeEditor();
        pre->releaseResources();
        post->releaseResources();
    }

    bool passed = false;

private:
    void closeEditor()
    {
        if (editor != nullptr) post->editorBeingDeleted (editor.get());
        editor.reset();
    }

    KirinHyphaEditor& shortcutEditor()
    {
        auto* result = dynamic_cast<KirinHyphaEditor*> (editor.get());
        require (result != nullptr, "shared actions require the real editor");
        return *result;
    }

    bool click (const char* id, bool requireVisible = true)
    {
        auto* button = dynamic_cast<juce::Button*> (find (*editor, id));
        require (button != nullptr && button->onClick, id);
        // Processor publication and the editor timer are independent; wait for the actual UI.
        if (! button->isEnabled() || (requireVisible && ! button->isVisible())) return false;
        button->onClick();
        return true;
    }

    void cue (std::int64_t position)
    {
        seek.store (position);
        play.store (true);
    }

    void selectBlindMode (int id)
    {
        auto* choice = dynamic_cast<juce::ComboBox*> (find (*editor, "local-blind-context"));
        require (choice != nullptr && choice->isVisible(), "actual Blind mode selector is available");
        choice->setSelectedId (id, juce::sendNotificationSync);
        require (post->meterContextPreference() == (channelCount == 1
            ? hypha::meter_context::MeterContext::twoMix : hypha::meter_context::MeterContext::trackStem)
            && post->scaleModePreference() == hypha::meter_context::ScaleMode::focus,
            "Blind mode selection preserves the ordinary meter context and custom scale");
    }

    void timerCallback() override
    {
        if (stage != reportedStage)
        {
            std::cout << "stage=" << stage << std::endl;
            reportedStage = stage;
        }
        // Only a hang ends here: an old Intel Mac needs over 40 s for the whole round trip.
        require (std::chrono::steady_clock::now() - started < std::chrono::seconds (80), "product round trip timed out");
        const auto state = post->localBlindProductView();
        const bool captureEnded = stage == 3 && state.phase == Phase::failed
            && state.failure == hypha::local_blind::ProductSessionFailure::captureResult
            && state.trial.failure == hypha::local_blind::TrialFailure::none;
        if (stage != 20 && ! captureEnded && (state.phase == Phase::failed || state.failure
            != hypha::local_blind::ProductSessionFailure::none || state.trial.failure != hypha::local_blind::TrialFailure::none))
        {
            std::cerr << "stage=" << stage << " phase=" << int (state.phase)
                      << " product_failure=" << int (state.failure)
                      << " trial_failure=" << int (state.trial.failure) << '\n';
            require (false, "product lifecycle failed");
        }
        switch (stage)
        {
            case 0:
            {
                if (! hypha::tests::fixtureStorageReady (*pre) || ! hypha::tests::fixtureStorageReady (*post)) break;
                if (! pairPreview)
                {
                    pairPreview = post->createPairPreview();
                    pairPreviewDemanded = false;
                }
                if (! pairPreviewDemanded)
                {
                    // The non-blocking product API deliberately reports transient service-lock
                    // contention as false. A UI timer retries instead of turning that bounded
                    // back-pressure into a product failure.
                    if (! hypha::pair_preview::request (pairPreview)) break;
                    pairPreviewDemanded = true;
                    pairPreviewRequestedAt = std::chrono::steady_clock::now();
                }
                KirinPairPreviewValue preview {};
                if (! kirin_hypha_pair_preview_poll (pairPreview.get(), &preview)) break;
                require (post->pairPreviewMatches (pairPreview.get()), "preview retains the current processor identity boundary");
                if (! preview.complete || ! preview.has_single)
                {
                    // PRE publication and discovery are independent. A scan can be empty or
                    // uncertain while the producer replaces its identity files. Retry the same
                    // exact scope after the service throttle instead of accepting partial evidence.
                    if (std::chrono::steady_clock::now() - pairPreviewRequestedAt
                        >= std::chrono::milliseconds (1050))
                    {
                        if (hypha::pair_preview::request (pairPreview))
                            pairPreviewRequestedAt = std::chrono::steady_clock::now();
                    }
                    break;
                }
                require (juce::String::fromUTF8 (preview.candidate.instance_id) == pre->instanceId(),
                         "complete live-runtime discovery exposes the exact sole PRE");
                require (post->setPairCandidate (pre->instanceId(), {}), "exact discovered PRE is selected");
                pairPreview.reset();
                ++stage;
                break;
            }
            case 1:
                if (post->pairStatus() != KIRIN_PAIR_STATUS_PAIRED) break;
                play.store (true);
                ++stage;
                break;
            case 2:
                if (! post->isPlaying() || ! post->heartbeatLive()) break;
                // Exact capture is the retained secondary engine, not the primary BLIND entry.
                if (post->requestLocalBlindProductCapture (hypha::meter_context::MeterContext::twoMix)
                    != hypha::local_blind::CaptureAdmission::ready) break;
                closeEditor();
                editor.reset (post->createEditorIfNeeded());
                editor->setSize (900, 600);
                editor->setVisible (true);
                stage = channelCount == 1 ? 20 : 3;
                break;
            case 20:
                if (state.phase != Phase::failed) break;
                if (state.preparationFailure != hypha::local_blind::PreparationFailure::gainUnavailable)
                {
                    // A stall of the test machine can end the capture for another reason before
                    // Gain Match runs (seen once on a Windows runner). Capture again: the typed gain
                    // failure must still follow.
                    std::cout << "capture ended before Gain Match: failure=" << int (state.failure)
                              << " preparation=" << int (state.preparationFailure) << std::endl;
                    require (recaptures < 3, "sparse audio under inherited 2MIX retains the typed gain failure");
                    if (state.canRecapture && click ("local-blind-capture")) ++recaptures;
                    break;
                }
                if (! state.canRecapture) break;
                if (const auto* choice = find (*editor, "local-blind-context");
                    choice == nullptr || ! choice->isVisible()) break; // UI observes processor facts asynchronously.
                selectBlindMode (2);
                if (! click ("local-blind-capture")) break;
                stage = 3;
                break;
            case 3:
                if (captureEnded)
                {
                    // A machine stall can end the capture itself (seen once on a Windows runner). Capture again the
                    // way it started (mono: the editor's button and mode; stereo: stage 2's request); 3 tries at most.
                    require (recaptures < 3, "the exact pair captures within three attempts");
                    if (state.canRecapture && (channelCount == 1 ? click ("local-blind-capture") : post->requestLocalBlindProductCapture (
                            hypha::meter_context::MeterContext::twoMix) == hypha::local_blind::CaptureAdmission::ready)) ++recaptures;
                    break;
                }
                if (state.phase != Phase::ready) break;
                std::cout << "prepared frames=" << state.frames << " channels=" << state.channels
                          << " gain_db=" << state.fixedPreGainDb << std::endl;
                require (state.frames == 192000 && state.channels == channelCount, "exact four-second pair prepares");
                require (state.gainPolicy == (channelCount == 1
                    ? hypha::local_blind::GainMatchPolicy::exactTrackEventEnergyV1
                    : hypha::local_blind::GainMatchPolicy::alignedActiveBlocksV1),
                    "explicit Blind mode is frozen in the actual prepared trial");
                require (std::abs (state.fixedPreGainDb + 6.0206) < 0.002,
                         "real FFI gain match measures the known gain within 0.002 dB");
                nativeStart = state.start;
                nativeEnd = state.start + state.frames;
                play.store (false);
                stage = 30;
                break;
            case 30:
                // INV-LC17: the named A/B first. PRE plays by name through one pass of the range.
                if (post->isPlaying() || ! click ("local-blind-named")) break;
                passNumber.store (3);
                cue (nativeStart - 1003);
                ++stage;
                break;
            case 31:
                if (! state.trial.named || ! state.trial.passComplete || state.trial.activeStimulus != 1) break;
                require (! state.trial.heardOneComplete && ! state.trial.canAnswer, "the named A/B counts nothing as heard");
                play.store (false);
                ++stage;
                break;
            case 32:
                // POST by name on a replay from before the range.
                if (post->isPlaying()) break;
                if (auto* button = dynamic_cast<juce::Button*> (find (*editor, "local-blind-source-2"));
                    button == nullptr || ! button->isVisible() || ! button->isEnabled()) break;
                (shortcutEditor().*shortcutMember (hypha::tests::ShortcutBlindSource {})) (2);
                passNumber.store (4);
                cue (nativeStart - 1003);
                ++stage;
                break;
            case 33:
                if (! state.trial.named || ! state.trial.passComplete || state.trial.activeStimulus != 2) break;
                require (correlationNamedPre.load() > 0 && correlationNamedPost.load() < 0,
                         "the named A/B played PRE, then POST, by name");
                play.store (false);
                stage = 4;
                break;
            case 4:
                if (post->isPlaying()) break;
                if (! click ("local-blind-start"))
                {
                    if (++waitingUi == 25)
                    {
                        const auto* control = find (*editor, "local-blind-start");
                        const auto* status = dynamic_cast<juce::Label*> (find (*editor, "local-blind-status"));
                        std::cout << "start visible=" << control->isVisible()
                                  << " enabled=" << control->isEnabled()
                                  << " status=" << (status != nullptr ? status->getText() : "missing") << std::endl;
                    }
                    break;
                }
                armedAt = std::chrono::steady_clock::now();
                stage = 40;
                break;
            case 40:
                // The user may arm the comparison, then start the stopped DAW later.
                if (std::chrono::steady_clock::now() - armedAt < std::chrono::milliseconds (200)) break;
                passNumber.store (1);
                cue (nativeStart - 1003);
                stage = 5;
                break;
            case 5:
                if (! state.trial.heardOneComplete || state.trial.pendingStimulus != 2) break;
                require (! state.trial.canAnswer, "first side alone cannot answer");
                (shortcutEditor().*shortcutMember (hypha::tests::ShortcutBlindReveal {}))();
                require (post->localBlindProductView().phase != Phase::revealed, "shared REVEAL rejects an unplayed source");
                play.store (false);
                ++stage;
                break;
            case 6:
                if (post->isPlaying()) break;
                require (state.trial.pendingStimulus == 2,
                         "completed source one arms source two without another click");
                passNumber.store (2);
                cue (nativeStart - 1003);
                ++stage;
                break;
            case 7:
                if (! state.trial.passComplete || ! state.trial.canAnswer) break;
                if (const auto* answer = find (*editor, "local-blind-answer-same");
                    answer == nullptr || ! answer->isVisible()) break;
                if (const auto* grip = find (*editor, "editor-resize-grip"); grip == nullptr || grip->isVisible())
                    require (false, "Blind holds the editor size, so its corner grip is hidden");
                if (const auto* reveal = find (*editor, "local-blind-reveal");
                    reveal == nullptr || reveal->isVisible())
                    require (false, "normal answer flow hides the redundant Reveal action");
                if (! click ("local-blind-answer-same")) break;
                ++stage;
                break;
            case 8:
                if (state.phase != Phase::revealed) break;
                stage = 9;
                break;
            case 9:
                if (state.phase != Phase::revealed) break;
                require ((correlationOne.load() > 0) == (state.trial.revealedOneSide == 1)
                             && correlationOne.load() * correlationTwo.load() < 0,
                         "revealed assignment agrees with the two distinct captured PCM outputs");
                if (auto* button = dynamic_cast<juce::Button*> (find (*editor, "local-blind-stop"));
                    button == nullptr || ! button->isVisible() || ! button->isEnabled()) break;
                (shortcutEditor().*shortcutMember (hypha::tests::ShortcutBlindEnd {}))();
                ++stage;
                break;
            case 10:
                if (state.phase != Phase::returnPending) break;
                // Reopening recovers explicit return; it must never resume the audition.
                if (! reopened)
                {
                    closeEditor();
                    editor.reset (post->createEditorIfNeeded());
                    editor->setSize (300, 200);
                    editor->setVisible (true);
                    reopened = true;
                }
                if (! click ("local-blind-return")) break;
                ++stage;
                break;
            case 11:
                if (state.phase != Phase::returned) break;
                if (auto* screen = find (*editor, "local-blind-screen"); screen != nullptr && screen->isVisible()) break;
                require (editor->isResizable(), "audio-confirmed return restores normal resize without Close");
                if (const auto* grip = find (*editor, "editor-resize-grip"); grip == nullptr || ! grip->isVisible())
                    require (false, "and shows the corner grip again");
                require (preTransparent.load() && postTransparent.load(), "normal PRE/POST paths stay bit identical");
                require (maximumCopyError.load() < 0.00004, "matched output stays within fixed-gain quantization bound");
                require (auditionSamples.load() >= 192000 * 2, "actual audio output covered both complete sides");
                std::cout << "Blind product: PASS (real C ABI, pair/PCM transport, named A/B, editor reopen, two complete passes,"
                             " answer/reveal/return); max_copy_error=" << maximumCopyError.load()
                          << " audition_samples=" << auditionSamples.load() << '\n';
                passed = true;
                stopTimer();
                juce::MessageManager::getInstance()->stopDispatchLoop();
                break;
        }
    }

    void processAudio()
    {
        hypha::tests::ProductTestClock wallClock;
        juce::AudioBuffer<float> buffer (channelCount, blockFrames);
        juce::MidiBuffer midi;
        auto next = std::chrono::steady_clock::now();
        while (running.load())
        {
            const auto nextPosition = seek.exchange (-1);
            if (nextPosition >= 0) clock.position = nextPosition;
            clock.playing = play.load();
            for (int c = 0; c < channelCount; ++c)
                for (int f = 0; f < blockFrames; ++f)
                    buffer.setSample (c, f, signal[static_cast<std::size_t> (clock.position + f) % signal.size()]);
            pre->processBlock (buffer, midi);
            for (int c = 0; c < channelCount; ++c)
                for (int f = 0; f < blockFrames; ++f)
                {
                    const auto expected = signal[static_cast<std::size_t> (clock.position + f) % signal.size()];
                    const auto actual = buffer.getSample (c, f);
                    if (std::memcmp (&actual, &expected, sizeof (float)) != 0) preTransparent.store (false);
                    buffer.setSample (c, f, expected * -0.5f);
                }
            post->processBlock (buffer, midi);
            const auto begin = nativeStart.load(), end = nativeEnd.load();
            for (int f = 0; f < blockFrames; ++f)
            {
                const auto position = clock.position + f;
                const bool inRange = end > begin && clock.playing && position >= begin && position < end;
                for (int c = 0; c < channelCount; ++c)
                {
                    const auto expected = signal[static_cast<std::size_t> (position) % signal.size()] * -0.5f;
                    const auto error = std::abs (buffer.getSample (c, f) - expected);
                    if (inRange && position >= begin + 240 && position < end - 240)
                    {
                        const auto output = buffer.getSample (c, f);
                        maximumCopyError.store (std::max (maximumCopyError.load(),
                            std::abs (std::abs (output) - std::abs (expected))));
                        const auto pass = passNumber.load();
                        auto& correlation = pass == 1 ? correlationOne : pass == 2 ? correlationTwo
                                          : pass == 3 ? correlationNamedPre : correlationNamedPost;
                        correlation.store (correlation.load() + output * -expected);
                    }
                    else if (! inRange && error != 0.0f) postTransparent.store (false);
                }
                if (inRange) ++auditionSamples;
            }
            if (clock.playing) clock.position += blockFrames;  clock.engine.advance (blockFrames);
            next += std::chrono::nanoseconds (static_cast<long long> (blockFrames) * 1'000'000'000 / 48000);
            wallClock.advanceBlock (blockFrames, 48000);
            std::this_thread::sleep_until (next);
        }
    }
    static constexpr int blockFrames = 2048;
    Clock clock;
    std::vector<float> signal;
    const int channelCount;
    std::unique_ptr<Processor> pre, post;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    std::thread audio;
    std::atomic<bool> running { true }, play { false }, preTransparent { true }, postTransparent { true };
    std::atomic<std::int64_t> seek { -1 }, nativeStart { 0 }, nativeEnd { 0 };
    std::atomic<std::uint64_t> auditionSamples { 0 };
    std::atomic<float> maximumCopyError { 0 };
    std::atomic<int> passNumber { 0 };
    std::atomic<double> correlationOne { 0 }, correlationTwo { 0 };
    std::atomic<double> correlationNamedPre { 0 }, correlationNamedPost { 0 }; // INV-LC17
    std::chrono::steady_clock::time_point started;
    std::chrono::steady_clock::time_point armedAt;
    std::chrono::steady_clock::time_point pairPreviewRequestedAt;
    hypha::pair_preview::Ticket pairPreview;
    int stage = 0, reportedStage = -1, waitingUi = 0, recaptures = 0;
    bool reopened = false, pairPreviewDemanded = false;
};
}
int main (int argc, char** argv)
{
    require (argc >= 2 && argc <= 4, "usage: product test S-1.wav [--track-mono] [--aax|--prefetch]");
    bool trackMono = false, aax = false;
    for (int i = 2; i < argc; ++i)
    {
        const std::string arg (argv[i]);
        if (arg == "--track-mono" && !trackMono) trackMono = true;
        else if (arg == "--aax" && !aax) aax = true;
        else if (arg == "--prefetch") hypha::tests::FixtureEngineClock::prefetchHost = true;
        else require (false, "unknown or repeated product fixture option");
    }
    auto signal = readFixture (argv[1]);
    if (trackMono) std::fill (signal.begin() + 48000, signal.end(), 0.0f); // the lower half is silent on a mono track
    ReferenceValidationStorageSandbox sandbox;
    // macOS JUCE resolves the home without HOME; keep PRE display files out of the real Kirin OS.
    hypha::pre_display::Controller::placeUnderForTest (sandbox.directory());
   #if JUCE_MAC
    initialiseBlindProductHostApplication();
   #endif
    juce::ScopedJuceInitialiser_GUI init;
    // The shipping editors here run under simulated wrappers: they stay in English (INV-S40).
    hypha::i18n::holdLanguage (true);
    ProductContract contract (std::move (signal), trackMono, aax);
    juce::MessageManager::getInstance()->runDispatchLoop();
    return contract.passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
