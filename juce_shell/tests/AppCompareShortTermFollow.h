#pragma once
// Included by app_compare_measurement_test.cpp after its check() and includes.

// Isolate the independent three-second +10 LU guard. The matched base is unity; no step reaches the intersample peak ceiling.
// Calibrate the input with the independent REF K filter, not a dBFS shortcut.
// The App must weigh the sound exactly as C does at every rate: the limit is computed with
// the App's own filters and the target with C's, so a difference shows as a wrong reduction.
template <int rate>
static void checkShortTermFollowAt()
{
    constexpr int frames = rate / 100;
    struct Source
    {
        float pcm[frames] {};
        float sample (int i) const noexcept { return pcm[i / 2]; }
    };
    Source low;
    for (int i = 0; i < frames; ++i)
        low.pcm[i] = static_cast<float> (0.075 * std::sin (2.0 * std::acos (-1.0) * 1000.0 * i / rate));
    hypha::reference_audition::KWeighting filter;
    hypha::reference_audition::KWeighting::State state {};
    filter.configure (rate);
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
        guard.configure (rate);
        const int delay = guard.delaySamples(); // the App plays 5 ms late, both channels
        float before[frames] {};
        double in = 0, out = 0;
        for (int tick = 0; tick < 3000; ++tick)
        {
            const auto& block = tick < 1000 ? low : high;
            const bool limited = guard.inspect (block, frames, 2, 1.f, target, false);
            if (rise == 12 && (tick == 1099 || tick == 1199))
                check (limited == (tick == 1199), "three-second energy, not a momentary clamp");
            for (int i = 0; i < frames; ++i)
            {
                const auto x = i < delay ? before[frames - delay + i] : block.pcm[i - delay];
                const auto y = guard.output (0, i);
                if (tick < 1000 || rise <= 10)
                    check (x == y, "preserve dynamics within 10 LU");
                if (tick >= 2900) { in += x * x; out += y * y; }
            }
            std::copy (std::begin (block.pcm), std::end (block.pcm), before);
        }
        const auto db = 10.0 * std::log10 (out / in);
        check (std::abs (db + std::max (0, rise - 10)) < 0.01, "only the excess above 10 LU is reduced");
    }
}

static void checkShortTermFollow()
{
    checkShortTermFollowAt<44100>();
    checkShortTermFollowAt<48000>();
    checkShortTermFollowAt<88200>();
    checkShortTermFollowAt<96000>();
    checkShortTermFollowAt<176400>();
    checkShortTermFollowAt<192000>();
}

// Read the rendered samples after the look-ahead, with no peak or loudness reduction.
static void checkBaseGlide()
{
    struct Constant { float sample (int) const noexcept { return .1f; } } tone;
    constexpr int frames = 480;
    for (int direction : {-1, 1})
    {
        AppMonitor<frames> monitor;
        monitor.configure (48000);
        monitor.inspect (tone, frames, 2, 1.f, 1., false);
        const double slope = direction > 0 ? 6. : -24.;
        const float target = direction > 0 ? 2.f : .25f;
        for (int block = 0; block < 110; ++block)
        {
            check (! monitor.inspect (tone, frames, 2, target, 1., false), "unlimited base glide");
            for (int i = 0; i < frames; ++i)
            {
                const int n = std::max (0, block * frames + i + 1 - 240);
                const double expected = std::clamp (slope * n / 48000., 20. * std::log10 (.25), 20. * std::log10 (2.));
                const double actual = 20. * std::log10 (monitor.output (0, i) / .1);
                check (std::abs (expected - actual) < .00001, "base rises 6 dB/s and falls 24 dB/s without steps");
            }
        }
    }
}

// Each call feeds a real 50 ms stereo packet, renders POST and services the match worker.
// The two tones have opposite signs so a DAW fallback cannot pass for the App.
template<class Advance, size_t frames>
static void checkProgramme (Advance advance, RefOutput& route, float (&left)[frames], float (&right)[frames], bool opening)
{
    using Result = PostAppMatch::Result;
    static_assert (frames == 2400);
    constexpr unsigned quietBlocks = 40 * 20;
    const unsigned end = opening ? quietBlocks + 220 : 600;
    std::uint64_t revision = 0;
    float firstGain = 0.f, soft = 0.f;
    RefMeasurement recent;
    recent.reset (7);
    float acceptedGain = 0.f;
    for (unsigned n = 0; n < end; ++n)
    {
        const bool loud = opening ? n >= quietBlocks : (n / 20) % 2 != 0;
        const float level = loud ? (opening ? .2f : .1f) : .05f;
        check (advance (.1f, level, n >= 200) == (n < 199 ? Result::pending : Result::matched),
               "only the first ten seconds wait for a match");
        if (n == 199)
        {
            revision = route.matchFactsRevision();
            firstGain = route.initialMatchDisplay (7).baseGainDb;
            if (opening) check (std::abs (firstGain - 6.0206f) < .01f, "the quiet opening needs a boost");
        }
        if (n < 200) continue;
        check (route.observedOutputEpoch() == 7 && route.matchPercent() == 100 && route.matchFactsRevision() == revision,
               "background updates never restart the comparison");
        for (unsigned i = 492; i < frames; i += 48)
            check (left[i] < 0 && left[i] == right[i] && -left[i] <= .4001f, "continuous safe APP output");
        const float amplitude = -left[492];
        if (opening && n >= quietBlocks - 80 && n <= quietBlocks + 126)
        {
            // Independently meter the four quiet and six loud seconds in the recent window.
            float pcm[frames * 2];
            for (unsigned i = 0; i < frames; ++i)
                pcm[2*i] = pcm[2*i+1] = level * static_cast<float> (std::sin (i * 2.0 * std::acos (-1.) / 48));
            if (n < quietBlocks + 120) check (recent.push (pcm, frames, 48000, 2, 7), "ten-second source probe");
            if (n == quietBlocks + 126) // the glide to the gain of that second has ended
            {
                const auto plan = route.initialMatchDisplay (7);
                check (plan.baseGainDb == firstGain && plan.shortfallDb == 0.f, "the page keeps the gain of the match itself");
                acceptedGain = 20.f * std::log10 (amplitude / level);
                check (plan.known && acceptedGain < 0.f
                       && std::abs (recent.facts().lufs + acceptedGain - plan.originalDawLufs - 5.) < .01,
                       "the ten-second guard brings the recent window to +5 LU");
            }
        }
        if (! opening)
        {
            if (! loud) soft = amplitude;
            else check (soft > 0 && std::abs (amplitude / soft - 2.f) < .001f, "a 6 dB musical contrast survives");
            check (std::abs (20. * std::log10 (amplitude / level) - firstGain) < .001, "no gain chasing each verse");
        }
        else if (n == quietBlocks)
            check (std::abs (amplitude - .4f) < .001f, "contrast before the next measurement");
        else if (n == end - 1)
        {
            // Once the recent window is all loud, the remaining change is below the
            // 0.5 LU update threshold. The exact last published base still plays.
            check (route.initialMatchDisplay (7).baseGainDb == firstGain
                   && std::abs (20. * std::log10 (amplitude / .2) - acceptedGain) < .001,
                   "the loud passage keeps the measured reduction");
        }
    }
}
