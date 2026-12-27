#pragma once
#include "../../src/live_compare/LiveCompareLoopGuidance.h"
#include "../../src/live_compare/LiveCompareSession.h"
#include "../../src/live_compare/PairedAnalysisClock.h"
#include <array>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

// Playback that starts, stops and seeks inside a cycle, in hosts that certify no clock of their own.
// PRE sounds only as the exact PCM the physical chain delayed; anything unproven sounds POST.
namespace hypha::tests
{
struct CycleHost
{
    static constexpr int frames = 256;
    static constexpr double rate = 48000.0;
    std::unique_ptr<live_compare::Ring> ring = std::make_unique<live_compare::Ring>();
    live_compare::PreFeeder feeder;
    live_compare::RunOrigin postRun;
    live_compare::TimingObserver observer;
    live_compare::PostRenderer renderer;
    live_compare::PostLevel level;
    live_compare::PairedAnalysisClock analysis;
    std::vector<float> physical;
    std::int64_t clock = 1000, played = 0, from = 0;
    int delay = 0, length = 24000, base = 0; // base: where the range stands on the project's timeline
    // A range whose length is no whole number of samples, as most tempos make it: the host either keeps the exact
    // musical place (its laps then differ by one sample) or goes back by one whole number of samples every time.
    enum class Laps { whole, exact, roundedUp, roundedDown };
    Laps laps = Laps::whole;
    double musicalLength = 24000.0;
    int postUnclocked = 0, preUnclocked = 0; // callbacks left without a continuous clock
    bool established = false, noWrap = false, studioTail = false;
    live_compare::CycleRangeGate preGate, postGate; // as each plug-in reads its host
    bool playing = false, wrapsEarly = false, cycle = true, prePresent = true, postPresent = true;
    live_compare::ClockBasis basis = live_compare::ClockBasis::audioUnitRender;
    int accepted = 0, waited = 0, wrong = 0, paired = 0;

    explicit CycleHost (int chainDelay) : physical (static_cast<std::size_t> (chainDelay), 0.0f), delay (chainDelay)
    {
        ring->initialise (77, 48000); ring->header.demand.store (1);
        renderer.prepare (frames, 48000); level.configure (48000);
    }
    void start (std::int64_t position) { playing = true; played = 0; from = position; }
    // The host's compensated position: POST names the content it receives.
    std::int64_t project (std::int64_t behind) const
    {
        const auto linear = from + played - behind;
        if (! cycle || noWrap || from >= length || (from < 0 && linear < 0)) return linear;
        if (linear < 0 && ! wrapsEarly && played < behind) return linear; // pre-roll of the first lap
        if (laps == Laps::exact) return static_cast<std::int64_t> (std::floor (place (linear)));
        return live_compare::positiveModulo (linear, length);
    }
    // The chain's delay changes while everything plays on; what it holds is the audio it was given.
    void setDelay (int samples)
    {
        delay = samples; physical.clear();
        for (int back = samples; back > 0; --back) physical.push_back (static_cast<float> ((clock - back) % 65521) / 131072.0f);
    }
    double place (std::int64_t linear) const
    { const auto x = static_cast<double> (linear); return x - std::floor (x / musicalLength) * musicalLength; }
    void range (double samples, Laps how)
    {
        laps = how; musicalLength = samples;
        length = static_cast<int> (how == Laps::roundedUp ? std::ceil (samples) : std::floor (samples));
    }
    live_compare::BlockClock block (std::int64_t behind) const
    {
        auto result = blockFromZero (behind);
        result.project += base;
        if (studioTail && playing && behind > 0 && result.project < 0) ++result.project; // named one sample late there
        for (auto* beat : { &result.loop.ppq, &result.loop.start, &result.loop.end }) *beat += base / 24000.0;
        return result;
    }
    live_compare::BlockClock blockFromZero (std::int64_t behind) const
    {
        live_compare::BlockClock result;
        result.clock = clock; result.project = playing ? project (behind) : from; result.frames = frames;
        result.playing = playing; result.projectValid = result.clockValid = true;
        result.clockBasis = static_cast<std::uint8_t> (basis);
        if (studioTail && playing && behind > 0) // Studio Pro's AU: the tail before the start, PPQ held there
        {
            result.project = project (0) - behind;
            const bool exact = laps == Laps::exact && cycle && ! noWrap && from + played >= 0;
            const auto beat = (exact ? place (from + played) : static_cast<double> (project (0))) - static_cast<double> (behind);
            result.loop = { cycle, true, std::max (0.0, beat) / 24000.0, 0,
                            (laps == Laps::whole ? static_cast<double> (length) : musicalLength) / 24000.0, 120 };
            return result;
        }
        const auto linear = from + played - behind;
        const bool folded = laps == Laps::exact && playing && cycle && ! noWrap && linear >= 0;
        result.loop = { cycle, true, (folded ? place (linear) : static_cast<double> (result.project)) / 24000.0, 0,
                        (laps == Laps::whole ? static_cast<double> (length) : musicalLength) / 24000.0, 120 };
        return result;
    }
    void callback()
    {
        using namespace live_compare;
        std::array<float, frames> source {}, output {};
        for (int i = 0; i < frames; ++i)
            source[static_cast<std::size_t> (i)] = static_cast<float> ((clock + i) % 65521) / 131072.0f;
        output = source;
        for (auto& sample : output)
            if (delay > 0) { physical.push_back (sample); sample = physical.front(); physical.erase (physical.begin()); }
        const auto expected = output;
        auto pre = block (0), post = block (delay);
        pre.loop = preGate.apply (pre.loop, playing); post.loop = postGate.apply (post.loop, playing);
        if (postUnclocked > 0) { --postUnclocked; post.clockValid = false; }
        if (preUnclocked > 0) { --preUnclocked; pre.clockValid = false; }
        const float* input[] { source.data() };
        if (prePresent) feeder.feed (*ring, pre, input, 1);
        if (postPresent)
        {
            postRun.observe (post, rate);
            TimingSnapshot snapshot;
            if (! readTiming (ring->header.timing, snapshot)) throw std::runtime_error ("metadata");
            const auto evidence = observer.observe (snapshot, post, rate, ringCapacityFrames, true, &postRun);
            established = evidence.hasEstablishedK();
            const auto blocked = pairingLoopBlock (post, true, false, evidence, true);
            analysis.observeLocal (post, rate, true);
            analysis.observePair (post, evidence, qualifiedAudioUnitPair (snapshot.block, post, evidence));
            // The product's re-entry after a stop or seek (NamedReentry) asks for a fresh admission.
            if (evidence.valid && renderer.needsNewAdmission()) renderer.renewNamedTiming();
            renderer.adoptInitialTiming (*ring, post, evidence);
            float* io[] { output.data() };
            const auto report = renderer.render (*ring, 77, 48000, post, io, 1, true, 1.0f, level, 1.0f, 1.0f, false,
                blocked == LoopPairingBlock::auCycle ? RecoveryReason::cycleUnverified : RecoveryReason::none);
            if (evidence.valid && evidence.k != delay) ++wrong;
            if (report.stableSource && report.preAudible && output != expected) ++wrong;
            if (! report.preAudible && output != expected) ++wrong;
            if (report.preAudible) ++accepted; else if (playing) ++waited;
            if (analysis.paired.valid) ++paired;
        }
        clock += frames;
        if (playing) played += frames;
    }
    void run (int callbacks) { for (int i = 0; i < callbacks; ++i) callback(); }
    void count() { accepted = waited = paired = 0; }
};

}
#include "CycleRangeTest.h"
namespace hypha::tests
{
// What may be called a seen start.
inline void verifyRunStartProof()
{
    using namespace live_compare;
    const auto require = [] (bool ok, const char* why) { if (! ok) throw std::runtime_error (why); };
    CycleHost host (0); // one beat per 24000 samples, range [0, 24000)
    const auto at = [&] (std::int64_t clock, std::int64_t project, bool playing)
    {
        host.clock = clock; host.playing = playing; host.from = project;
        return host.block (0);
    };
    {
        RunOrigin run;
        run.observe (at (0, 23700, false), host.rate);
        run.observe (at (256, 23700, true), host.rate);
        require (run.sawStart(), "a stop right before playback shows the start");
        auto wrapped = at (512, 0, true); // a wrap whose PPQ the timeline cannot name
        wrapped.loop.ppq = 0.5;
        run.observe (wrapped, host.rate);
        require (! run.sawStart(), "a jump back over the range is not the host settling its first report");
    }
    {
        RunOrigin late;
        late.observe (at (0, 0, false), host.rate);
        auto unclocked = at (256, 0, true); unclocked.clockValid = false;
        late.observe (unclocked, host.rate);
        late.observe (at (512, 256, true), host.rate);
        require (! late.sawStart(), "playback that began without a clock has no seen start");
        host.length = 96000;
        RunOrigin run;
        run.observe (at (0, 0, false), host.rate);
        run.observe (at (256 + 100000, 30000, true), host.rate); // a lap went by unobserved
        require (! run.sawStart(), "an old stop does not show a start nobody observed");
        run.observe (at (200000, 6000, false), host.rate);
        run.observe (at (200000 + 256 + 200000, 6000, true), host.rate);
        require (run.sawStart(), "a host resting its plug-ins while stopped resumes where it stood");
        host.length = 24000;
    }
    {
        auto pre = at (0, 0, true), post = at (0, 0, true);
        pre.presentationSource = post.presentationSource = 1;
        pre.outputPresentationValid = post.outputPresentationValid = true;
        pre.outputPresentationSamples = 4096;
        require (presentationContradicts (pre, post, 0) && ! presentationContradicts (pre, post, 4096),
                 "positions never overrule the reported presentation delay");
        require (! sameRun (24000, 0, 12000, 0, host.rate, 12000.0) && sameRun (256, 0, 0, 0, host.rate, 12000.0),
                 "starts a lap apart are two runs");
        // PRE from 13920, POST first called after the wrap of a 14400-sample range: same run length, another lap.
        require (! sameLap (1000, 1000 - 13920, 1480, 1480, 14400.0), "a start seen on one side only is no pair");
        require (sameLap (1000, 1000 - 13920, 1000, 1000 - 13408, 14400.0), "a delay named in the start is one");
    }
    for (const auto basis : { ClockBasis::audioUnitRender, ClockBasis::vst3Continuous })
    {
        // The same through the whole path: POST is not called at all for the first blocks, across the wrap.
        CycleHost missed (0); missed.basis = basis; missed.length = 14336;
        missed.run (8); missed.start (14336 - 512);
        missed.postPresent = false; missed.run (2); missed.postPresent = true; missed.run (600);
        require (missed.wrong == 0, "a side that missed the wrap never plays the other lap");
    }
}

// One side reports no clock for a moment in the middle of a cycle: the comparison comes back by itself.
inline void verifyClockComesBack()
{
    const auto require = [] (bool ok, const char* why) { if (! ok) throw std::runtime_error (why); };
    for (const auto basis : { live_compare::ClockBasis::audioUnitRender, live_compare::ClockBasis::vst3Continuous })
        for (const int delay : { 0, 512, 4096 })
            for (const bool post : { true, false })
                for (const int missing : { 1, 40, 230 }) // the last is longer than two laps
                {
                    CycleHost host (delay); host.basis = basis;
                    host.run (8); host.start (3000); host.run (200);
                    require (host.wrong == 0 && host.accepted > 140, "the cycle is compared");
                    for (int turn = 0; turn < 3; ++turn)
                    {
                        (post ? host.postUnclocked : host.preUnclocked) = missing;
                        host.run (missing + 100 + 13 * turn); host.count(); host.run (200);
                        require (host.wrong == 0, "a lost clock never brings another lap");
                        require (host.accepted == 200, "PRE sounds again without a restart");
                        if (basis == live_compare::ClockBasis::audioUnitRender)
                            require (host.paired == 200, "the difference comes back without a restart");
                    }
                }
    for (const int at : { 172, 173, 174, 175, 176, 177, 178 }) // a wrap right behind the return leaves no origin at all
        for (const bool post : { true, false })
        {
            CycleHost host (512); host.run (8); host.start (3000); host.run (at);
            (post ? host.postUnclocked : host.preUnclocked) = 1;
            host.run (60); host.count(); host.run (200);
            require (host.wrong == 0 && host.accepted == 200 && host.paired == 200, "sound and difference return together");
        }
    for (const int changed : { 510, 511, 513, 514, 4096, 6001, 11000 })
    {
        // The delay between the two changed while the clock was away: the old one is not taken again, and the new
        // one is measured while the cycle goes on.
        CycleHost host (512); host.run (8); host.start (3000); host.run (200);
        host.postUnclocked = 4; host.run (2);
        host.setDelay (changed);
        host.count(); host.run (4);
        require (host.wrong == 0 && host.accepted == 0, "another delay is not the proven one");
        host.run (100); host.count(); host.run (300);
        require (host.wrong == 0 && host.accepted == 300 && host.paired == 300, "the new delay is measured without a restart");
    }
}

// At most tempos a range is no whole number of samples (one bar at 123 BPM and 48 kHz: 93658.54). Whatever the host
// does with the fraction, lap after lap is compared as at 120 BPM, and always with the exact PCM.
inline void verifyLapsOfAFractionalRange()
{
    using namespace live_compare;
    const auto require = [] (bool ok, const char* why) { if (! ok) throw std::runtime_error (why); };
    for (const auto basis : { ClockBasis::audioUnitRender, ClockBasis::vst3Continuous })
        for (const int delay : { 0, 512, 4096 })
            for (const auto laps : { CycleHost::Laps::exact, CycleHost::Laps::roundedUp, CycleHost::Laps::roundedDown })
                for (const double samples : { 23414.634, 44307.692, 21333.333 })
                {
                    CycleHost host (delay); host.basis = basis; host.range (samples, laps);
                    host.run (8); host.start (0); host.run (40); host.count();
                    const int twelve = static_cast<int> (12 * samples / CycleHost::frames);
                    host.run (twelve);
                    require (host.wrong == 0, "a fraction of a sample never brings other PCM");
                    require (host.accepted == twelve, "PRE goes on sounding lap after lap");
                    if (basis == ClockBasis::audioUnitRender)
                        require (host.paired == twelve, "the difference goes on lap after lap");
                }
    // A delay that changes while the cycle plays, by as little as one sample, is not covered by the rounding.
    for (const auto laps : { CycleHost::Laps::whole, CycleHost::Laps::exact, CycleHost::Laps::roundedUp, CycleHost::Laps::roundedDown })
        for (const int changed : { 511, 513, 510, 514, 0, 700, 4096 })
            for (const int at : { 100, 137, laps == CycleHost::Laps::whole ? 94 : 92 })
            {
                CycleHost host (512); host.range (laps == CycleHost::Laps::whole ? 24000.0 : 23414.634, laps);
                host.run (8); host.start (0); host.run (at);
                require (host.wrong == 0 && host.accepted > at - 20, "the first delay is proven");
                const bool across = host.project (0) < host.project (512);
                require (across == (at < 100), "the last of the three has a wrap between PRE and POST");
                host.setDelay (changed); host.count(); host.run (3);
                const int seen = host.wrong;
                require (seen == 0, "the block that disagrees is already POST");
                host.run (120); host.count(); host.run (400);
                require (host.wrong == seen && host.accepted == 400 && host.paired == 400, "the new delay is measured while it plays");
            }
    // Once the laps are known to differ, a wrap between PRE and POST is the lap PRE measured last: one sample shows.
    for (const int delay : { 512, 4096 })
        for (const int changed : { delay - 1, delay + 1 })
            for (int lap = 3; lap < 8; ++lap)
            {
                CycleHost host (delay); host.range (44307.692, CycleHost::Laps::exact);
                host.run (8); host.start (0); host.run (static_cast<int> ((lap * 44307.692 - 256) / 256));
                while (host.project (0) >= delay) host.run (1);
                require (host.wrong == 0 && host.accepted > 300, "the first delay is proven");
                host.setDelay (changed); host.count(); host.run (delay / 256 + 200); host.count(); host.run (300);
                require (host.wrong == 0 && host.accepted == 300 && host.paired == 300, "the new delay is measured while it plays");
            }
    {
        // The one block a lap whose last tail sample Studio Pro's AU rounds up to the start is not another delay.
        CycleHost host (4096); host.range (24064, CycleHost::Laps::whole); host.studioTail = true;
        host.cycle = false; host.run (8); host.start (255); host.run (50);
        host.cycle = true; host.count(); host.run (94 * 6);
        require (host.wrong == 0 && host.accepted == 94 * 6, "a rounded last sample of the tail leaves PRE sounding");
    }
    // The same tail in a range that is no whole number of samples, at zero and further into the project.
    for (const double samples : { 23414.634, 21333.333 })
        for (const auto laps : { CycleHost::Laps::exact, CycleHost::Laps::roundedUp, CycleHost::Laps::roundedDown })
            for (const int base : { 0, 48000 })
                for (const int by : { 0, 2, -2 })
                {
                    CycleHost host (4096); host.basis = ClockBasis::audioUnitRender; host.base = base;
                    host.range (samples, laps); host.studioTail = true;
                    host.cycle = false; host.run (8); host.start (255); host.run (50);
                    host.cycle = true; host.run (12); host.count(); host.run (90 * 4);
                    require (host.wrong == 0 && host.accepted == 90 * 4, "a fraction of a sample a lap leaves PRE sounding");
                    host.setDelay (4096 + by); host.count(); host.run (90 * 2);
                    require (host.wrong == 0, "two samples more or less are another delay from its first block");
                }
    // Playback that began a sample before the range is inside it from then on, for this check as well.
    for (const int changed : { 511, 513, 4096 })
    {
        CycleHost host (512); host.run (8); host.start (-1); host.run (100);
        require (host.wrong == 0 && host.accepted > 80, "a start on the edge of the range is compared");
        host.setDelay (changed); host.count(); host.run (3);
        require (host.wrong == 0, "one sample is seen after a start on the edge as well");
    }
    {
        // A seek back by exactly the length of the range, to well before it: no wrap.
        const LoopContext from { true, true, 66000 / 24000.0, 2.0, 3.0, 120 };
        auto to = from; to.ppq = 42256 / 24000.0;
        require (! loopPositionMatches (from, 66000, 256, to, 42256, 48000), "a seek of one range is a seek");
        auto edge = from; edge.ppq = 71744.4 / 24000.0; to.ppq = 48000.4 / 24000.0;
        require (loopPositionMatches (edge, 71744, 256, to, 48000, 48000), "the end of the range is its start");
    }
    // Wherever the blocks fall, the lap that ends a fraction of a sample before the musical end is still that lap.
    for (const auto laps : { CycleHost::Laps::exact, CycleHost::Laps::roundedUp, CycleHost::Laps::roundedDown })
        for (int offset = 0; offset < CycleHost::frames; ++offset)
        {
            CycleHost host (0); host.range (23414.634, laps); host.run (4); host.start (offset); host.run (30);
            host.count(); host.run (200);
            require (host.wrong == 0 && host.waited == 0 && host.paired == 200, "no alignment of blocks and laps interrupts PRE");
        }
    // One sample between two laps is the same range; two are an edit nobody named.
    const auto lapsOf = [] (std::initializer_list<int> lengths)
    {
        LoopCycleMeter meter; LoopCycleReading last; bool changed = false;
        std::int64_t clock = 0, project = 300; // no block ends on the edge itself
        for (const int length : lengths)
            for (; ; )
            {
                BlockClock block; block.playing = block.clockValid = block.projectValid = true;
                block.frames = 1000; block.clock = clock; block.project = project;
                block.loop = { true, true, static_cast<double> (project) / 24000.0, 0, 20000.5 / 24000.0, 120 };
                last = meter.observe (block, 48000); changed = changed || last.changed;
                clock += 1000; project += 1000;
                if (project >= length) { project -= length; break; }
            }
        return std::make_pair (last, changed);
    };
    const auto even = lapsOf ({ 20000, 20000, 20000, 20000 }), uneven = lapsOf ({ 20000, 20001, 20000, 20001, 20000 });
    require (even.first.known && even.first.exact && ! even.second && even.first.published() == 20000, "equal laps are a length");
    require (uneven.first.known && ! uneven.first.exact && ! uneven.second && uneven.first.published() < 0,
             "laps one sample apart are one range, and no modulus");
    require (lapsAgree (20000, 20000) && ! lapsAgree (20000, 20001) && lapsAgree (-20000, 20001)
             && ! lapsAgree (-20000, 20002) && ! lapsAgree (0, -20000), "two lengths of one range");
}

// PRE read earlier than the proven place, for a delay the host does not report, stays inside the generation of the clock
// that proves the place. The chain's report changes here while everything plays on, inside one run of written audio.
inline void verifyReadsStayInTheirGeneration (int delay, std::uint32_t reported)
{
    using namespace live_compare;
    const auto require = [] (bool ok, const char* why) { if (! ok) throw std::runtime_error (why); };
    auto ring = std::make_unique<Ring>();
    ring->initialise (77, 48000); ring->header.demand.store (1);
    PreFeeder feeder;
    TimingObserver observer;
    Consumer consumer;
    std::array<float, 256> audio {}, left {}, right {};
    const float* input[] { audio.data() };
    float* output[] { left.data(), right.data() };
    std::int64_t changedAt = 0;
    int before = 0, waited = 0, after = 0;
    for (int i = 0; i < 160; ++i)
    {
        BlockClock pre;
        pre.clock = 1000 + i * 256; pre.project = i * 256; pre.frames = 256;
        pre.playing = pre.clockValid = pre.projectValid = true;
        pre.presentationSource = 1; pre.outputPresentationValid = true;
        pre.outputPresentationSamples = i < 60 ? reported : reported + 256u;
        auto post = pre;
        post.project -= delay; post.outputPresentationSamples = 0;
        if (i == 60) changedAt = pre.clock;
        audio.fill (i < 60 ? 0.25f : 0.5f);
        feeder.feed (*ring, pre, input, 1);
        TimingSnapshot snapshot;
        require (readTiming (ring->header.timing, snapshot), "metadata");
        const auto evidence = observer.observe (snapshot, post, 48000.0, ringCapacityFrames);
        if (evidence.valid && consumer.needsNewAdmission()) consumer.reset();
        consumer.adoptInitialTiming (*ring, post, evidence);
        const auto decision = consumer.process (*ring, 77, 48000, post, output, 2, AlignValue { 4096 });
        const bool accepted = decision.verdict == Verdict::accepted;
        if (i < 60) before += accepted ? 1 : 0;
        else if (accepted)
        {
            ++after;
            require (decision.preStart == post.clock - delay - 4096 && decision.preStart >= changedAt && left[0] == 0.5f,
                     "no audio from before the clock was proven again");
        }
        else if (decision.kValid && decision.verdict == Verdict::beforeRun) ++waited;
    }
    require (before > 20 && after > 50 && waited > 0, "PRE sounds before the change and again after it");
}

inline void verifyRunOriginCycle()
{
    const auto require = [] (bool ok, const char* why) { if (! ok) throw std::runtime_error (why); };
    for (const auto basis : { live_compare::ClockBasis::audioUnitRender, live_compare::ClockBasis::vst3Continuous,
                              live_compare::ClockBasis::pluginFrames })
        for (const int delay : { 0, 512, 4096 })
        {
            CycleHost host (delay); host.basis = basis;
            host.run (8); // stopped, as when the project opens
            host.start (3000); host.run (700); // more than seven laps
            require (host.wrong == 0 && host.accepted > 640 - delay / 256 * 2, "playback started inside a cycle sounds PRE");
            if (basis == live_compare::ClockBasis::audioUnitRender)
                require (host.paired > 640 - delay / 256 * 2, "the same start gives the difference display");
            host.playing = false; host.run (12); host.count();
            host.start (0); host.run (400);
            require (host.wrong == 0 && host.accepted > 340 - delay / 256 * 2, "stop and play again needs no other step");
            host.count(); host.start (9000); host.run (300); // a click in the ruler while the cycle plays
            require (host.wrong == 0 && host.accepted > 240 - delay / 256 * 2, "a seek keeps the proven distance");
        }
    {
        // Paired in a later lap: both sides already saw the same start.
        CycleHost host (512); host.run (8); host.start (0);
        host.run (350);
        host.observer.reset(); host.count(); host.run (200);
        require (host.wrong == 0 && host.accepted > 160, "a PRE chosen in a later lap finds the shared start");
    }
    {
        // Neither side saw the start: a lap cannot be named, so PRE is never guessed.
        CycleHost host (512); host.start (0); host.run (300);
        require (host.wrong == 0 && host.accepted == 0, "a run joined in the middle is not guessed");
        host.playing = false; host.run (4); host.start (0); host.run (200);
        require (host.wrong == 0 && host.accepted > 150, "one restart is enough, with Cycle on");
    }
    {
        // POST inserted two laps after PRE: the origins belong to different laps.
        CycleHost host (0); host.postPresent = false; host.run (8); host.start (0); host.run (220);
        host.postPresent = true; host.run (200);
        require (host.wrong == 0 && host.accepted == 0, "origins of different laps are not a distance");
    }
    {
        // The chain is longer than the whole range and the host names it a lap early.
        CycleHost host (24000 + 512); host.wrapsEarly = true;
        host.run (8); host.start (0); host.run (500);
        require (host.wrong == 0, "a delay longer than the cycle never sounds another lap");
    }
    {
        // A short range: the early-wrapped position leaves only the remainder of the delay.
        CycleHost host (12512); host.length = 2400; host.wrapsEarly = true;
        host.run (8); host.start (2000); host.run (400);
        require (host.wrong == 0, "a short range never turns a long delay into its remainder");
    }
    {
        // POST gets no clock for exactly the first lap of a short range: its start was not seen.
        CycleHost host (0); host.length = 9600; host.run (8); host.postUnclocked = 9600 / 256 + 1;
        host.start (0); host.run (300);
        require (host.wrong == 0, "a start observed one lap late is not the shared start");
    }
    {
        // A new pair reads one PRE report again and again.
        CycleHost host (4096); host.run (8); host.start (0); host.run (100);
        host.prePresent = false; host.observer.reset(); host.run (14);
        require (! host.established, "one PRE report is one observation");
    }
    verifyRunStartProof();
    verifyClockComesBack();
    verifyLapsOfAFractionalRange();
    verifyReadsStayInTheirGeneration (512, 512);
    verifyReadsStayInTheirGeneration (4096, 4096); // the whole of both reads lies before the change at first
    verifyPlaybackOutsideRange();
    verifyCycleSwitchedOnNearItsEnd();
    std::cout << "Cycle started, stopped, sought and joined: PASS" << std::endl;
}
}
