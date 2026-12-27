// Internal implementation fragment: included at the original scope.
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

// N321: independent analytic amplitude ratio, fixed same-rate detached PCM.
static void measureQualifiedRateAndGate()
{
    constexpr std::uint64_t epoch = 17;
    const auto make = [] (int rate, double peak) {
        std::vector<float> block (static_cast<std::size_t> (rate / 100));
        for (std::size_t i = 0; i < block.size(); ++i)
            block[i] = static_cast<float> (peak * std::sin (2 * std::acos (-1.0) * 1000 * i / rate));
        return block;
    };
    for (int rate : {44100, 48000, 96000})
    {
        const auto aBlock = make (rate, 0.2);
        const auto eBlock = make (rate, 0.1);
        const auto silentSignal = make (rate, 0.000001);
        RefMeasurement a, e, q;
        a.reset (epoch); e.reset (epoch); q.reset (epoch);
        for (int i = 0; i < 1000; ++i)
        {
            if (i == 999)
                check (planMatch (a.facts(), e.facts(), epoch).status == MatchStatus::waiting,
                       "one of the required physical timeslices still missing");
            check (a.push (aBlock.data(), int (aBlock.size()), rate, 1, epoch)
                   && e.push (eBlock.data(), int (eBlock.size()), rate, 1, epoch)
                   && q.push (silentSignal.data(), int (silentSignal.size()), rate, 1, epoch),
                   "all complete mono frames within one native rate and epoch");
        }
        const auto p = planMatch (a.facts(), e.facts(), epoch);
        check (p.status == MatchStatus::ready && std::abs (p.targetDb - 20 * std::log10 (2.0)) <= 0.03
               && p.shortfallDb() == 0.0, "known 2:1 ratio, no peak headroom limit");
        check (planMatch (a.facts(), q.facts(), epoch).status == MatchStatus::waiting,
               u8"below −70 LUFS never mints a matching plan");
        const auto nextRate = rate == 48000 ? 96000 : 48000;
        check (! e.push (eBlock.data(), int (eBlock.size()), nextRate, 1, epoch)
               && planMatch (a.facts(), e.facts(), epoch).status == MatchStatus::waiting,
               "rate change invalidates prior measurement");
    }

    const MatchFacts a {-17.0, -2.0, 100, 70, epoch};
    const MatchFacts e {-23.0, -3.0, 100, 65, epoch};
    const auto cap = planMatch (a, e, epoch, 3.0);
    check (cap.status == MatchStatus::insufficientHeadroom && cap.targetDb == 2.0
           && cap.safeMaximumDb == 2.0 && cap.shortfallDb() == 4.0,
           u8"−1 dBTP caps +6 LU at +2 dB and reports 4 dB unfulfilled; no extra manual lift");
    auto onBoundary = a;
    onBoundary.lufs = -20.5;
    const auto tolerant = planMatch (onBoundary, e, epoch);
    check (tolerant.status == MatchStatus::ready && tolerant.targetDb == 2.0 &&
           tolerant.shortfallDb() == 0.5, "exactly 0.5 LU is inside admission tolerance but true ceiling deficit remains visible");
}

// Explicit native rate/block matrix; separate from real-device APP, and
// from timing of the actual Windows/macOS source or monitor.
static void rateBufferMatrix()
{
    constexpr int rates[] {44100, 48000, 88200, 96000, 176400, 192000};
    constexpr int sizes[] {32, 64, 128, 256, 512, 1024, 2048};
    for (int rate : rates) for (int frames : sizes)
    {
        RefMeasurement a, e;
        constexpr std::uint64_t epoch = 154;
        a.reset (epoch); e.reset (epoch);
        const bool native = rate == 44100 || rate == 48000 || rate == 96000;
        float aa[2048] {}, ee[2048] {};
        if (! native)
        {
            check (! a.push (aa, frames, rate, 1, epoch), "unsupported native APP rate must not select E");
            continue;
        }
        // Continuous independently known ratio; each block respects the
        // requested size, with the exact final remaining frames not zero-padded.
        for (int at = 0; at < rate * 10;)
        {
            const auto n = std::min (frames, rate * 10 - at);
            for (int i = 0; i < n; ++i)
            {
                aa[i] = static_cast<float> (0.2 * std::sin (2 * std::acos (-1.0) * 1000 * (at + i) / rate));
                ee[i] = aa[i] * 0.5f;
            }
            check (a.push (aa, n, rate, 1, epoch) && e.push (ee, n, rate, 1, epoch),
                   "valid native APP blocks");
            at += n;
        }
        const auto plan = planMatch (a.facts(), e.facts(), epoch);
        check (plan.status == MatchStatus::ready && std::abs (plan.targetDb - 20.0 * std::log10 (2.0)) <= 0.03,
               "matching uses duration, not callback count");
        check (planMatch (a.facts(), e.facts(), epoch + 1).status == MatchStatus::waiting,
               "retired generation must not apply gain");
    }
}
