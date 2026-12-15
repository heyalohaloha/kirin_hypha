#include "../src/app_compare/AppCompareMatch.h"
#include "../src/app_compare/AppCompareRefMeasurement.h"
#include "../src/app_compare/AppCompareLatency.h"
#include "../src/app_compare/PostAppMatch.h"
#include "../src/app_compare/PostHelperAudioIngress.h"
#include "../tools/app_compare_mac/TapWireAdapter.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

using namespace hypha::app_compare;

static void check (bool ok, const char* what)
{
    if (!ok) { std::cerr << what << '\n'; std::exit (1); }
}

static void match (int which)
{
    MatchFacts a {-20, -5, 100, 70, 1}, e {-16, -2, 100, 65, 1};
    if (which == 1)
    {
        check (planMatch (a,e,1).targetDb == -4, "equal-duration, same-epoch facts");
        e.windowTicks = 99;
        check (planMatch (a,e,1).status == MatchStatus::waiting, "different windows");
    }
    if (which == 2)
    {
        e.peakDbtp = 0;
        a.lufs = -16.4;
        check (planMatch (a,e,1).status == MatchStatus::insufficientHeadroom, "peak cannot permit equality");
        a.lufs = -17;
        const auto p = planMatch (a,e,1,3);
        check (p.status == MatchStatus::ready && p.targetDb == -1 && p.safeMaximumDb == -1, "peak clamp");
        e.lufs = -21;
        check (planMatch (a,e,1).status == MatchStatus::insufficientHeadroom, "no room to boost E");
        // Test assumptions only: the observed sample peaks are used as if
        // they were measured true peaks. Actual admission uses measured dBTP.
        const auto probe = [] (double daw, double app, double peak) {
            return planMatch ({daw, -2, 100, 100, 1}, {app, 20 * std::log10 (peak), 100, 100, 1}, 1);
        };
        const auto full = probe (-18.14576, -19.51216, 0.577745);
        check (admissiblePlan (full, 1) && std::abs (full.targetDb - 1.36640) < 1e-5
               && full.shortfallDb() == 0.0, "the measured difference fits");
        const auto partial = probe (-11.44528, -20.95811, 0.461793);
        check (admissiblePlan (partial, 1) && std::abs (partial.targetDb - 5.71105) < 1e-5
               && std::abs (partial.shortfallDb() - 3.80178) < 1e-5, "only safe gain, explicit deficit");
        const auto boundary = planMatch ({-20,-2,100,100,1}, {-21.5,-2,100,100,1}, 1);
        check (boundary.targetDb == 1 && boundary.shortfallDb() == 0, "no notice at 0.5 dB");
    }
    if (which == 3)
    {
        e.gatedBlocks = 29;
        check (planMatch (a,e,1).status == MatchStatus::waiting, "short programme");
        e.gatedBlocks = 30;
        e.peakDbtp = std::numeric_limits<double>::quiet_NaN();
        check (planMatch (a,e,1).status == MatchStatus::waiting, "unknown true peak");
        e.peakDbtp = -2;
        check (planMatch (a,e,2).status == MatchStatus::waiting, "stale measurement");
    }
    if (which == 4)
    {
        MatchSlew slew;
        auto p = planMatch (a,e,1);
        check (!slew.prepare (p,2), "stale plan cannot start a new epoch");
        check (slew.prepare (p,1) && slew.gainDb == -4, "prime while inaudible");
        p = planMatch (a,e,1,-3);
        check (slew.advance (p,1,48000) && std::abs (slew.gainDb + 4.0025) < 1e-9, "bounded down slew");
        p = planMatch (a,e,1,3);
        check (slew.advance (p,1,48000) && std::abs (slew.gainDb + 4.00225) < 1e-9, "bounded up slew");
        e.peakDbtp = 3.01;
        check (!slew.advance (planMatch (a,e,1),1,48000), "do not use unsafe prior gain");
        e.peakDbtp = -2;
        const auto fresh = planMatch (a,e,1);
        check (!slew.advance (fresh,1,48000), "a retirement requires explicit readmission");
        check (slew.prepare (fresh,1), "explicit valid readmission");
        auto unsafe = fresh;
        unsafe.targetDb = std::numeric_limits<double>::quiet_NaN();
        check (!slew.advance (unsafe,1,48000), "nonfinite gain plan returns to A");
        unsafe = fresh;
        unsafe.safeMaximumDb = 0.1;
        unsafe.targetDb = 0.1;
        check (!slew.prepare (unsafe,1), "a malformed ready plan cannot amplify E");
        check (slew.prepare (fresh,1), "start with both measured facts");
        const MatchFacts missing {};
        check (!slew.advance (planMatch (a,missing,1),1,48000), "missing E measurement returns to A");
        check (!slew.advance (fresh,1,48000), "stale ready plan cannot restart E after missing measurement");
        check (!slew.advance (planMatch (a,e,1),2,48000), "epoch change");
    }
    if (which == 5)
    {
        const auto originalA = a;
        check (planMatch (a,e,1,-100).targetDb == -7, "bounded local manual trim");
        check (a.lufs == originalA.lufs && a.peakDbtp == originalA.peakDbtp, "A is not altered");
        check (planMatch (a,e,1,100).targetDb == -1, "local trim stays within three dB");
    }
}

static void measureSyntheticWindows()
{
    RefMeasurement a, e;
    a.reset (7);
    e.reset (7);
    constexpr auto rate = 48000;
    constexpr int frames = 2400;
    float samplesA[frames] {}, samplesE[frames] {};
    for (int i=0; i<frames; ++i)
    {
        // Whole periods per block; A and E need not share song position.
        samplesA[i] = static_cast<float> (0.1 * std::sin (i * 2 * std::acos (-1.0) * 1000 / rate));
        samplesE[i] = static_cast<float> (0.2 * std::sin ((i+7) * 2 * std::acos (-1.0) * 1000 / rate));
    }
    for (int i=0; i<200; ++i)
    {
        check (a.push (samplesA,frames,rate,1,7) && e.push (samplesE,frames,rate,1,7), "finite REF sample blocks");
        if (i==198) check (planMatch (a.facts(),e.facts(),7).status == MatchStatus::waiting, "wait for full 10 s");
    }
    const auto p = planMatch (a.facts(),e.facts(),7);
    check (p.status == MatchStatus::ready && std::abs (p.targetDb + 6.0206) < 0.03, "real REF estimator matches scaled tones");
    check (!e.push (samplesE,frames,44100,1,7) && planMatch (a.facts(),e.facts(),7).status == MatchStatus::waiting,
           "format movement invalidates the previous window");
}

// The matched base is unity; no step reaches the intersample peak ceiling.
// Calibrate the input with the independent REF K filter, not a dBFS shortcut.
static void checkShortTermFollow()
{
    constexpr int frames = 480;
    struct Source
    {
        float pcm[frames] {};
        float sample (int i) const noexcept { return pcm[i / 2]; }
    };
    Source low;
    for (int i = 0; i < frames; ++i)
        low.pcm[i] = static_cast<float> (0.075 * std::sin (2.0 * std::acos (-1.0) * i / 48));
    hypha::reference_audition::KWeighting filter;
    hypha::reference_audition::KWeighting::State state {};
    filter.configure (48000);
    double target = 0;
    for (int t = 0; t < 100; ++t)
        for (float x : low.pcm)
        {
            const auto k = filter.filter (x, state);
            if (t == 99) target += 2.0 * k * k / frames;
        }

    for (int rise : {3, 6, 9, 12, 20})
    {
        Source high = low;
        for (auto& x : high.pcm) x = static_cast<float> (x * std::pow (10.0, rise / 20.0));
        AppMonitor<frames> guard;
        guard.configure (48000);
        double in = 0, out = 0;
        for (int tick = 0; tick < 3000; ++tick)
        {
            const auto& block = tick < 1000 ? low : high;
            const bool limited = guard.inspect (block, frames, 2, 1.f, target, false);
            if (rise == 12 && (tick == 1099 || tick == 1199))
                check (limited == (tick == 1199), "three-second energy, not a momentary clamp");
            for (int i = 0; i < frames; ++i)
            {
                const auto x = block.pcm[i], y = guard.output (x, i);
                if (tick < 1000 || rise <= 10)
                    check (x == y, "preserve dynamics within 10 LU");
                if (tick >= 2900) { in += x * x; out += y * y; }
            }
        }
        const auto db = 10.0 * std::log10 (out / in);
        check (std::abs (db + std::max (0, rise - 10)) < 0.01, "only the excess above 10 LU is reduced");
    }
}

// Compare the callback limiter with the independent REF worker at all product rates.
// Use callbacks shorter than the FIR as well as odd and long blocks.
static void checkPeakJoins()
{
    for (int rate : {44100, 48000, 96000})
    {
        struct Source
        {
            float pcm[2 * 257] {};
            float sample (int at) const noexcept { return pcm[at]; }
        } input;
        AppMonitor<257> guard;
        guard.configure (rate);
        hypha::reference_audition::TargetPeakWindow raw, after;
        constexpr int sizes[] {1, 5, 17, 257, 3, 63};
        float out[2 * 257] {};
        bool indicated = false;
        for (int at = 0, step = 0; at < rate / 10; ++step)
        {
            const int n = std::min (sizes[step % 6], rate / 10 - at);
            for (int i = 0; i < n; ++i)
            {
                input.pcm[2 * i] = ((at + i) & 2) ? -0.8f : 0.8f;
                input.pcm[2 * i + 1] = input.pcm[2 * i] * -0.5f;
            }
            // Loudness target above this test signal: only true peak should act.
            indicated |= guard.inspect (input, n, 2, 1.f, 100.0, false);
            for (int i = 0; i < n; ++i)
            {
                out[2 * i] = guard.output (input.pcm[2 * i], i);
                out[2 * i + 1] = guard.output (input.pcm[2 * i + 1], i);
                check (out[2 * i] != 0.f && out[2 * i + 1] == -0.5f * out[2 * i],
                       "short-block peak control keeps both channels linked and audible");
            }
            raw.push (input.pcm, n, rate, 2);
            after.push (out, n, rate, 2);
            at += n;
        }
        // Freeze reduction through a long silent passage. Exercise the TP
        // path independently of the loudness envelope, including its tail.
        input = {};
        guard.inspect (input, 1, 2, 1.f, 100.0, false, false);
        const auto firstQuiet = guard.output (1.f, 0);
        for (int j = 0; j < rate; j += 257)
            guard.inspect (input, 257, 2, 1.f, 100.0, false, false);
        check (firstQuiet > 0 && firstQuiet < 1 && guard.output (1.f, 256) == firstQuiet,
               "silence cannot release the previous reduction");
        input.pcm[0] = 8.f;
        guard.inspect (input, 1, 2, 1.f, 100.0, false, false);
        check (guard.output (8.f, 0) > 0.f && guard.output (8.f, 0) < 0.891251f,
               "freezing loudness does not freeze true-peak protection");
        check (indicated && raw.window (1) > monitorCeilingDbtp && after.window (1) <= monitorCeilingDbtp,
               "true peak stays below ceiling across callback joins");
    }
}

// Exercise the product preparation path without a hand-supplied gain plan.
static void prepareProduct (float appLevel, PostAppMatch::Result expected)
{
    namespace wire = kirin::app_compare::wire;
    using Result = PostAppMatch::Result;
    constexpr PostHelperHello offer {PostHelperHelloKind::offer, 7, 11, 12};
    constexpr unsigned frames = 2400;
    constexpr auto permission = PostHelperRefCommands::CaptureAdmission::userPermitted;
    constexpr RefOutput::Callback playback {true, false, false, false, false, 0};
    mac::TapWireAdapter sender;
    sender.identity = {11, 12, 7, 1};
    sender.clockDomain = sender.tickNumerator = sender.tickDenominator = 1;
    const RefOutput::Format format {sender.identity, 48000, 1, wire::Layout::stereoLR, 200000000};
    RefOutput route (true);
    check (route.armQuiescent (format, offer.epoch, true), "arm with measurement");
    const PostAppMatch::Clock::time_point start {};
    PostAppMatch worker (offer.epoch, start);
    std::array<std::uint8_t, mac::TapWireAdapter::maxPacketBytes> bytes {};
    float a[frames] {}, b[frames * 2] {}, left[frames] {}, right[frames] {};
    float* output[] {left, right};
    for (unsigned i = 0; i < frames; ++i)
    {
        const auto sine = static_cast<float> (std::sin (i * 2.0 * std::acos (-1.0) / 48));
        a[i] = 0.1f * sine;
        b[2 * i] = b[2 * i + 1] = -appLevel * sine;
    }
    RefMeasurement monitored, raw;
    monitored.reset (offer.epoch);
    raw.reset (offer.epoch);
    const bool boosted = appLevel == 0.05f;
    const int last = expected == Result::matched ? 401 : 201;
    for (int turn = 1; turn <= last; ++turn)
    {
        if (turn > 201)
        {
            const float level = ! boosted && turn <= 221 ? 0.6f : appLevel;
            for (unsigned i = 0; i < frames; ++i)
            {
                // Two callbacks with sample peaks below -1 dBFS but intersample
                // peaks above the limit at unity. Include the join and return.
                const float x = boosted && (turn == 301 || turn == 302)
                    ? ((i & 2u) ? -0.8f : 0.8f) : -level * (a[i] / 0.1f);
                b[2 * i] = b[2 * i + 1] = x;
            }
            check (raw.push (b, frames, 48000, 2, offer.epoch), "raw reference probe");
        }
        const auto now = static_cast<std::uint64_t> (turn) * 50000000;
        const auto size = sender.encode ({{48000, 2}, b, frames, now, offer.epoch}, bytes.data(), bytes.size());
        check (forwardAdmittedPostHelperAudio (route, offer, format, permission, bytes.data(), size, now + 1)
               == PostHelperAudioResult::forwarded, "fresh product PCM");
        if (turn == 1)
        {
            PostAppMatch stale (offer.epoch + 1, start), waiting (offer.epoch, start);
            check (stale.service (route, start) == Result::failed, "wrong match epoch");
            check (waiting.service (route, start + std::chrono::seconds (65)) == Result::pending, "silence cannot expire the choice");
            route.select (true);
        }
        std::memcpy (left, a, sizeof a);
        std::memcpy (right, a, sizeof a);
        bool claimed = false;
        const bool rendered = route.render (output, 2, frames, 48000, now + 2, playback, [&] { claimed = true; });
        if (turn <= 200 || expected != Result::matched)
            check (! rendered && ! claimed && ! route.observedOutputEpoch()
                   && ! std::memcmp (left, a, sizeof a) && ! std::memcmp (right, a, sizeof a),
                   "measurement and refusal leave both A channels bit identical");
        else
        {
            check (rendered && claimed && route.observedOutputEpoch() == offer.epoch
                   && left[12] != 0.f && right[12] == left[12], "continuous measured APP output");
            if (turn == 201)
                check (std::abs (left[12] + 0.1f) < 0.001f && ! route.monitorLimited(),
                       "full measured match for louder and quieter sources");
            if (turn > 201)
            {
                for (unsigned i = 0; i < frames; ++i)
                {
                    check (left[i] == right[i] && std::abs (left[i]) <= 0.891251f
                           && std::abs (left[i]) <= std::abs (b[2 * i]) * (boosted ? 2.001f : 1.f),
                           "linked output stays below the ceiling and approved gain");
                    b[2 * i] = left[i];
                    b[2 * i + 1] = right[i];
                }
                check (monitored.push (b, frames, 48000, 2, offer.epoch), "audible reference probe");
                if (! boosted && turn == 221)
                    check (! route.monitorLimited() && std::abs (left[12] + 0.3f) < 0.002f,
                           "a 9.54 dB rise retains the approved match gain");
                if (turn == 300 || turn == 401)
                    check (! route.monitorLimited() && std::abs (left[12] + 0.1f) < 0.001f,
                           "level returned without reselecting APP");
                if (boosted && turn == 301)
                    check (route.monitorLimited(), "intersample overshoot lights amber now");
            }
        }
        check (worker.service (route, start + std::chrono::milliseconds (50 * turn))
               == (turn < 200 ? Result::pending : expected), "ten-second result");
    }
    if (boosted)
        check (raw.facts().peakDbtp > monitorCeilingDbtp && monitored.facts().peakDbtp <= monitorCeilingDbtp,
               "independent REF true peak remains safe even after positive initial gain");
    if (appLevel == 0.f)
        check (route.armed() && route.matchPercent() == 50 && route.wantsApp()
               && route.dawSignal() && ! route.appSignal() && ! route.observedOutputEpoch(),
               "silent E must stay selected; only the DAW half is complete");
    route.stop();
    route.releaseMatchInputQuiescent();
    check (worker.service (route, start) == Result::failed && ! route.observedOutputEpoch(), "retired match");
}

// Exercise separate sources through the product wire and output. Silent PCM is
// present on the transport, not simulated by skipping packets or callbacks.
enum class TickOrder { same, dawFirst, appFirst, alternating };
static float prepareIndependent (TickOrder order)
{
    namespace wire = kirin::app_compare::wire;
    using Result = PostAppMatch::Result;
    constexpr PostHelperHello offer {PostHelperHelloKind::offer, 7, 11, 12};
    constexpr unsigned frames = 2400;
    constexpr auto permission = PostHelperRefCommands::CaptureAdmission::userPermitted;
    constexpr RefOutput::Callback playback {true, false, false, false, false, 0};
    mac::TapWireAdapter sender;
    sender.identity = {11, 12, 7, 1};
    sender.clockDomain = sender.tickNumerator = sender.tickDenominator = 1;
    const RefOutput::Format format {sender.identity, 48000, 1, wire::Layout::stereoLR, 200000000};
    RefOutput route (true);
    check (route.armQuiescent (format, offer.epoch, true), "arm with measurement");
    const PostAppMatch::Clock::time_point start {};
    PostAppMatch worker (offer.epoch, start);
    std::array<std::uint8_t, mac::TapWireAdapter::maxPacketBytes> bytes {};
    float a[frames] {}, b[frames * 2] {}, left[frames] {}, right[frames] {};
    float* output[] {left, right};
    unsigned turn = 0;
    const auto advance = [&] (float dawLevel, float appLevel, bool listen) {
        ++turn;
        for (unsigned i = 0; i < frames; ++i)
        {
            const auto sine = static_cast<float> (std::sin (i * 2.0 * std::acos (-1.0) / 48));
            a[i] = dawLevel * sine;
            b[2 * i] = b[2 * i + 1] = -appLevel * sine;
            left[i] = right[i] = a[i];
        }
        const auto now = static_cast<std::uint64_t> (turn) * 50000000;
        const auto size = sender.encode ({{48000, 2}, b, frames, now, offer.epoch}, bytes.data(), bytes.size());
        check (forwardAdmittedPostHelperAudio (route, offer, format, permission, bytes.data(), size, now + 1)
               == PostHelperAudioResult::forwarded, "independent tick ingress");
        if (turn == 1) route.select (true);
        bool claimed = false;
        const bool rendered = route.render (output, 2, frames, 48000, now + 2, playback, [&] { claimed = true; });
        check (rendered == listen && claimed == listen, "no output until both sides are ready");
        if (! listen)
            check (! route.observedOutputEpoch() && ! std::memcmp (left, a, sizeof a)
                   && ! std::memcmp (right, a, sizeof a), "DAW unchanged during measurement");
        return worker.service (route, start + std::chrono::milliseconds (50 * turn));
    };
    unsigned ac = 0, ec = 0;
    const auto tick = [&] (float da, float app, bool countA, bool countE) {
        check (advance (da, app, false) == Result::pending, "no half tick");
        check (route.matchPercent() == (ac + ec) / 2, "no partial 100 ms tick");
        if (countA && ac < 100) ++ac;
        if (countE && ec < 100) ++ec;
        const bool ready = ac == 100 && ec == 100;
        check (advance (da, app, false) == (ready ? Result::matched : Result::pending), "exact completion");
        check (route.matchPercent() == (ac + ec) / 2, "mean of capped DAW and APP counts");
        if (! ready)
            check (route.dawSignal() == countA && route.appSignal() == countE, "side-specific gate");
    };
    if (order == TickOrder::same)
        for (int n = 0; n < 100; ++n) tick (.1f, .2f, true, true);
    else if (order == TickOrder::alternating)
        for (int n = 0; n < 100; ++n)
        {
            tick (.1f, .000001f, true, false);
            tick (.000001f, .2f, false, true);
        }
    else
    {
        const bool first = order == TickOrder::dawFirst;
        for (int n = 0; n < 100; ++n)
            tick (first ? .1f : 0.f, first ? 0.f : .2f, first, ! first);
        check (route.matchPercent() == 50 && ! route.observedOutputEpoch(), "one complete side cannot publish");
        tick (0.f, 0.f, false, false);
        // The first side has already contributed its exact 10 s. A louder
        // passage before the other side catches up must not replace it.
        for (int n = 0; n < 20; ++n)
            tick (first ? .6f : 0.f, first ? 0.f : .6f, first, ! first);
        for (int n = 0; n < 100; ++n)
            tick (first ? 0.f : .1f, first ? .2f : 0.f, ! first, first);
    }
    check (advance (.1f, .2f, true) == Result::matched && route.observedOutputEpoch() == offer.epoch
           && std::abs (left[12] + .1f) < .001f && left[12] == right[12], "linked measured output");
    route.stop();
    route.releaseMatchInputQuiescent();
    return left[12];
}

static LatencyPulse pulse (unsigned rate, std::uint64_t i, std::uint64_t epoch = 1, std::uint64_t clock = 2)
{
    const auto ns = 1'000'000'000 + i * 1'000'000'000;
    return { epoch, clock, i, i * rate, ns, ns + 10'000 + i, ns + 30'000 + i * 2, false };
}

static void latency (int which)
{
    const unsigned rates[] = {44100,48000,96000};
    if (which < 7)
    {
        const auto rate = rates[(which-1)/2];
        const auto channels = static_cast<unsigned> ((which-1)%2+1);
        LatencyProbe probe (rate,channels,1,2);
        for (std::uint64_t i=1; i<=20; ++i)
            check (probe.add (pulse (rate,i)), "valid ordered pulse");
        const auto r = probe.report();
        check (r.samples == 20 && r.sequenceGaps == 0 && r.invalidOrLost == 0, "count samples");
        check (r.captureToHandoff.p50 == 10010 && r.handoffToCallback.p95 == 20019
            && r.captureToCallback.maximum == 30040, "distinct latency segments");
        check (r.hasDrift && r.captureClockDriftPpm == 0, "stable capture clock");
    }
    else if (which == 7)
    {
        LatencyProbe old (48000,2,1,2), resumed (48000,2,2,2);
        auto lost = pulse (48000,2);
        lost.lost = true;
        check (old.add (pulse (48000,1)) && !old.add (lost) && old.add (pulse (48000,3)), "loss, gap");
        check (old.report().sequenceGaps == 1 && old.report().invalidOrLost == 1, "separate counters");
        check (!resumed.add (pulse (48000,4)) && resumed.add (pulse (48000,1,2)), "restart drops stale pulsed data");
        check (resumed.report().samples == 1 && !resumed.report().hasDrift, "new generation cold");
    }
    else if (which == 8)
    {
        LatencyProbe device (96000,1,3,4);
        check (!device.add (pulse (96000,1,3,2)) && device.add (pulse (96000,1,3,4)), "clock change");
        auto second = pulse (96000,2,3,4);
        second.captureNs += 1000;
        check (device.add (second), "monotonic new device");
        check (std::abs (device.report().captureClockDriftPpm - 1.0) < 1e-6, "known drift");
    }
}

int main (int argc, char** argv)
{
    if (argc != 3) return 1;
    const auto id = std::atoi (argv[2]);
    if (std::string (argv[1]) == "match" && id >= 1 && id <= 5) match (id);
    else if (std::string (argv[1]) == "match" && id == 6)
    {
        measureSyntheticWindows();
        checkShortTermFollow();
        checkPeakJoins();
        prepareProduct (0.2f, PostAppMatch::Result::matched);
        prepareProduct (0.05f, PostAppMatch::Result::matched);
        const auto paired = prepareIndependent (TickOrder::same);
        for (auto mode : {TickOrder::dawFirst, TickOrder::appFirst, TickOrder::alternating})
            check (std::abs (prepareIndependent (mode) - paired) < .0001f, "same gain regardless of tick order");
        prepareProduct (0.0f, PostAppMatch::Result::pending);
    }
    else if (std::string (argv[1]) == "latency" && id >= 1 && id <= 8) latency (id);
    else return 1;
}
