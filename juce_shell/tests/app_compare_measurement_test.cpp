#include "../src/app_compare/AppCompareMatch.h"
#include "../src/app_compare/AppCompareRefMeasurement.h"
#include "../src/app_compare/AppCompareLatency.h"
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
        check (planMatch (a,e,1).status == MatchStatus::insufficientHeadroom, "cannot boost E to A");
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
        check (planMatch (a,e,1,100).targetDb == -1, "trim cannot amplify E");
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
    else if (std::string (argv[1]) == "match" && id == 6) measureSyntheticWindows();
    else if (std::string (argv[1]) == "latency" && id >= 1 && id <= 8) latency (id);
    else return 1;
}
