#include <memory>
#include "ContentAnalysisProductFixture.h"
#include "LogicCycleProductTest.h"
#include "MidSideContinuityProductTest.h"

namespace
{
using namespace content_analysis_product;
using namespace hypha::live_compare;

void warmup (Fixture& fixture, bool spectrum)
{
    fixture.until ([&] { return fixture.zeroDelta (spectrum); }, "aligned data after warmup");
}

void loseProof (Fixture& fixture, bool spectrum)
{
    fixture.postClock.available = false;
    if (fixture.reaper) fixture.postClock.positionAvailable = false;
    fixture.block(); fixture.noDelta (spectrum);
    fixture.postClock.available = fixture.postClock.positionAvailable = true;
}

void recoverProof (Fixture& fixture, bool spectrum)
{
    loseProof (fixture, spectrum);
    fixture.until ([&] { return fixture.zeroDelta (spectrum); }, "fresh data after proof recovery");
}

// Playback was already inside the Cycle when Hypha first saw it: nothing says which lap each side is on.
void unverifiedCycle (Fixture& fixture, bool spectrum)
{
    int localObservations = 0;
    for (int i = 0; i < 400; ++i)
    {
        KirinSpectrumStats before {}, after {};
        const bool dropObserved = spectrum && i >= 80 && fixture.post->spectrumStats (before);
        fixture.block(); fixture.cycleGuidance();
        if (!spectrum) { fixture.noDelta (false); continue; }
        auto batchHeap = std::make_unique<KirinSpectrumBatch>();
        auto& batch = *batchHeap;
        std::uint64_t postContinuity = 0, deltaContinuity = 0;
        const bool received = fixture.post->pollSpectrumBatch (batch, &postContinuity, &deltaContinuity);
        require (!received || batch.latest.has_data == 0, "lost proof clears FREQ");
        if (i < 80 || !received) continue;
        if (batch.latest.post_has_data == 0)
        {
            const bool haveDrop = dropObserved && fixture.post->spectrumStats (after);
            const auto drops = haveDrop && after.dropped_blocks >= before.dropped_blocks
                ? static_cast<std::int64_t> (after.dropped_blocks - before.dropped_blocks) : -1;
            const auto clock = LiveTimingFixtureAccess::aaxLocalClock (*fixture.post);
            std::cerr << "POST FREQ first missing block=" << fixture.callbacks << " cycleBlock=" << i
                      << " status=" << int (batch.latest.status) << " delta=" << int (batch.latest.has_data)
                      << " postContinuity=" << postContinuity << " deltaContinuity=" << deltaContinuity
                      << " batchCount=" << batch.count << " endSample=" << batch.latest.presentation_end_samples
                      << " postDropChange=" << drops << " localClock=" << clock.valid
                      << " causeEvidence=" << (!clock.valid ? "local-clock-unavailable" : drops > 0
                          ? "input-drop-observed" : "no-local-drop-observed") << '\n';
        }
        require (batch.latest.post_has_data != 0, "unverified paired AU Cycle keeps POST FREQ");
        ++localObservations;
    }
    require (! spectrum || localObservations > 250, "POST FREQ is sustained during unverified Cycle");
}

// What the guidance asks for, with the Cycle still on: both sides start in the same lap, away from its edges.
void restartPlaybackInCycle (Fixture& fixture)
{
    fixture.preClock.playing = fixture.postClock.playing = false;
    const auto length = fixture.preClock.loopSamples;
    const auto inside = [&]
    {
        const auto at = positiveModulo (fixture.preClock.content, length);
        return at > length / 4 && at < length / 2;
    };
    for (int i = 0; i < 24 || ! inside(); ++i) fixture.block();
    fixture.preClock.playing = fixture.postClock.playing = true;
}

void cycleListenRecovery (Fixture& fixture, bool spectrum, bool blind)
{
    auto& post = *fixture.post;
    require (post.startLiveCompare() == StartResult::started, "LISTEN starts while waiting for Cycle proof");
    post.selectLiveComparePre (true);
    for (int i = 0; i < 16; ++i)
    {
        fixture.block(); fixture.noDelta (spectrum); fixture.cycleGuidance();
        require (juce::String (hypha::live_compare_ui::namedRecovery (post.liveCompareStatus())).isEmpty(),
                 "short Cycle wait is silent while the same callback refuses PRE");
    }
    fixture.until ([&] { return post.liveCompareStatus().prolongedWait; }, "Cycle wait reaches guidance boundary");
    require (juce::String (hypha::live_compare_ui::namedRecovery (post.liveCompareStatus()))
        == "Restart playback once to compare (POST)", "prolonged LISTEN has the callback's Cycle reason");
    if (blind)
    {
        require (post.beginLiveBlind() == StartResult::started, "BLIND may prepare but not audition an unverified Cycle");
        for (int i = 0; i < 16; ++i)
        {
            fixture.block(); post.serviceLiveBlind(); fixture.noDelta (spectrum); fixture.cycleGuidance();
            const auto state = post.liveBlindStatus();
            require (state.stage == BlindStage::preparing && ! state.trial.active,
                     "initial Cycle wait never starts an anonymous trial");
            require (hypha::live_blind_ui::screenFor (state, true, 1.0f).recovery == "Restart playback once to compare",
                     "BLIND preparing has Cycle guidance");
        }
    }
    post.finishLiveCompare();
    fixture.until ([&] { return ! post.liveCompareStatus().finishing; }, "END completes during the Cycle wait");
    restartPlaybackInCycle (fixture);
    fixture.until ([&] { return fixture.zeroDelta (spectrum) && ! post.analysisPairingLoopBlocked(); },
                   "playing again restores delta inside the Cycle");
    require (post.startLiveCompare() == StartResult::started, "LISTEN starts inside the Cycle");
    // From here every POST sample is compared with the physical-delay input: another lap cannot pass.
    post.selectLiveComparePre (true); fixture.auditionAllowed = true;
    fixture.until ([&] { return post.liveCompareStatus().preAudible; }, "the seen start gives PRE audition");
    const auto audibleFrom = fixture.callbacks;
    const auto lap = static_cast<std::uint64_t> (fixture.preClock.loopSamples / fixture.frames);
    std::uint64_t audible = 0;
    while (fixture.callbacks < audibleFrom + 2 * lap) { fixture.block(); audible += post.liveCompareStatus().preAudible; }
    require (audible > 2 * lap * 9 / 10, "PRE stays audible round the Cycle");
    if (blind)
    {
        require (post.beginLiveBlind() == StartResult::started, "BLIND begins inside the Cycle");
        // MATCH needs at least three seconds of actual input history, not three wall seconds.
        // Its worker still gets wall time via block pacing; no history or receipt is fabricated.
        fixture.until ([&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; },
                       "MATCH and BLIND work inside the Cycle");
    }
    post.finishLiveCompare();
    fixture.until ([&] { return ! post.liveCompareStatus().finishing; },
                   blind ? "END returns after recovered BLIND" : "END returns after recovered LISTEN");
    fixture.auditionAllowed = false;
}

void run (Fixture& fixture, const juce::String& phase, bool au)
{
    const bool cycleWait = phase == "cycle_listen" || phase == "cycle_blind";
    fixture.preClock.loop = fixture.postClock.loop = cycleWait; // already going round when the pair is made
    fixture.until ([&] { return fixture.post->setPairCandidate (fixture.pre->instanceId(), {}); }, "select PRE");
    if (cycleWait)
    {
        for (bool spectrum : { true, false })
        {
            hypha::analysis::Demand demand;
            demand.kind = spectrum ? hypha::analysis::Kind::spectrum : hypha::analysis::Kind::sharpDelta;
            require (fixture.post->setAnalysisDemand (fixture.owner, demand), "demand accepted");
            for (int i = 0; i < 16; ++i) fixture.block();
            if (spectrum)
            {
                unverifiedCycle (fixture, spectrum);
                cycleListenRecovery (fixture, spectrum, phase == "cycle_blind");
            }
            else warmup (fixture, spectrum); // the seen start holds for the other view too
        }
        return;
    }
    for (bool spectrum : { true, false })
    {
        std::cerr << (spectrum ? "FREQ" : "SHARP/PSB") << " " << phase << std::endl;
        // Each CTest phase establishes its own prerequisites. Switching demand here still
        // exercises FREQ -> SHARP in one session on the real PRE/POST workers.
        fixture.preClock.loop = fixture.postClock.loop = false;
        hypha::analysis::Demand demand;
        demand.kind = spectrum ? hypha::analysis::Kind::spectrum : hypha::analysis::Kind::sharpDelta;
        require (fixture.post->setAnalysisDemand (fixture.owner, demand), "demand accepted");
        warmup (fixture, spectrum);
        if (phase == "linear") fixture.verifyAvailability (spectrum);
        else if (phase == "recovery")
        {
            if (au)
            {
                fixture.preClock.projectWitness = false;
                for (int i = 0; i < 24; ++i) { fixture.block(); fixture.noDelta (spectrum); }
                fixture.preClock.projectWitness = true;
                fixture.until ([&] { return fixture.zeroDelta (spectrum); }, "independent project witness recovers");
            }
            recoverProof (fixture, spectrum);
        }
        else
        {
            // Cycle turned on in playback. The distance proven before is the physical delay, checked again after a
            // lost clock: the difference stays zero and comes back after every wrap.
            if (au) loseProof (fixture, spectrum);
            fixture.preClock.loop = fixture.postClock.loop = true;
            warmup (fixture, spectrum);
            fixture.verifyAvailability (spectrum);
            recoverProof (fixture, spectrum);
        }
    }
}

// Both sides re-prepare in playback, as after a buffer change: FREQ, SHARP and PSB come back.
void verifyReprepareProduct (Fixture& fixture)
{
    for (auto* processor : { fixture.pre.get(), fixture.post.get() })
        fixture.reprepare (*processor, fixture.frames * 2);
    for (bool spectrum : { true, false })
    {
        hypha::analysis::Demand demand;
        demand.kind = spectrum ? hypha::analysis::Kind::spectrum : hypha::analysis::Kind::sharpDelta;
        require (fixture.post->setAnalysisDemand (fixture.owner, demand), "demand accepted");
        fixture.preClock.loop = fixture.postClock.loop = false;
        fixture.until ([&] { return fixture.zeroDelta (spectrum); }, "analysis publishes again after both re-prepare");
    }
}
}

int main (int argc, char** argv)
try
{
    const auto started = hypha::tests::AnalysisTestClock::now();
    require (argc == 6 || argc == 7 || argc == 8,
             "layout, latency scenario, host, phase, CTest timeout; optional jitter or delay ms and cadence");
    const juce::String layout (argv[1]), scenario (argv[2]), host (argv[3]), phase (argv[4]);
    require (layout == "mono" || layout == "stereo", "unknown layout");
    require (scenario == "missing" || scenario == "omitted" || scenario == "included" || scenario == "zero", "unknown latency scenario");
    require (host == "content" || host == "au" || host == "reaper" || host == "logic", "unknown host");
    require (host != "reaper" || scenario == "missing", "REAPER has no presentation report");
    const bool cycle = phase == "cycle_listen" || phase == "cycle_blind";
    const bool logicPart = phase == "logic_freq_listen" || phase == "logic_sharp_listen" || phase == "logic_blind";
    require (phase == "linear" || phase == "loop" || phase == "recovery" || logicPart || cycle, "unknown phase");
    require ((host == "logic") == logicPart, "Logic cycle parts run only on the Logic host");
    require (! cycle || (host == "au" && scenario != "included"), "Cycle guidance needs unverified AU timing");
    const auto timeout = std::stoi (argv[5]);
    require (timeout > 15, "CTest timeout must leave time for failure diagnostics");
    hypha::tests::AnalysisPostDelay injectedDelay;
    if (argc == 7)
    {
        require (host == "reaper" && juce::String (argv[6]) == "jitter", "REAPER jitter preset required");
        injectedDelay = hypha::tests::reaperAnalysisJitterDelay();
    }
    if (argc == 8)
    {
        const auto milliseconds = std::stoi (argv[6]), every = std::stoi (argv[7]);
        require (milliseconds > 0 && every > 0, "positive delay and cadence required");
        injectedDelay = { milliseconds, static_cast<std::uint64_t> (every) };
    }
    ReferenceValidationStorageSandbox sandbox;
    hypha::pre_display::Controller::placeUnderForTest (sandbox.directory());
    juce::ScopedJuceInitialiser_GUI initialise;
    Fixture fixture (layout == "mono" ? 1 : 2, scenario, host == "au" || host == "logic", host == "reaper",
                     hypha::tests::analysisPhaseDeadline (started, timeout), host == "logic");
    fixture.injectedDelay = injectedDelay;
    try
    {
        if (layout == "stereo" && scenario == "zero" && host == "content" && phase == "linear")
        { verifyMidSideContinuityProduct (fixture); verifySpectrumContinuityProduct (fixture); }
        if (layout == "stereo" && scenario == "zero" && host == "au" && phase == "linear")
            verifySpectrumContinuityProduct (fixture);
        if (host == "logic")
            verifyLogicCycleProduct (fixture, phase == "logic_blind" ? LogicCyclePart::blind
                : phase == "logic_sharp_listen" ? LogicCyclePart::sharpListen : LogicCyclePart::freqListen);
        else run (fixture, phase, host == "au");
        if (layout == "stereo" && scenario == "zero" && (host == "content" || host == "au") && phase == "linear")
        {
            verifyReprepareProduct (fixture);
            verifySpectrumHistoryEndsProduct (fixture);
        }
        require (argc == 6 || fixture.injectedDelay.injections >= 3, "jitter regression must actually inject delays");
        require (argc != 7 || (fixture.preIntervals.gaps == 0 && fixture.postIntervals.gaps == 0),
                 "jitter must remain below the gap threshold on both PRE and POST");
    }
    catch (...)
    {
        std::cerr << "phase wall seconds " << std::chrono::duration<double> (
            hypha::tests::AnalysisTestClock::now() - started).count() << std::endl;
        fixture.diagnostics();
        throw;
    }
    fixture.diagnostics();
    std::cout << "Content analysis product: " << layout << " " << scenario << " " << host << " " << phase << " PASS\n";
}
catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
