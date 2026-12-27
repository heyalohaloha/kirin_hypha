#include "live_compare_offset_test.h"

#include "../../src/live_compare/LiveCompareMatch.h"
#include "../../src/live_compare/LiveCompareOffset.h"
#include "../../src/live_compare/LiveCompareDecimate.h"
#include "AaxChunkChain.h"
#include "DefectAlignmentDiagnostics.h"
#include "../ChainMusic.h"

#include <chrono>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

// INV-LC7: the content offset between POST and PRE as the clocks map them. A delayed copy is found
// to the sample; EQ, level and polarity do not move it; silence, a pure tone and an echo claim
// nothing wrong.
namespace
{
using namespace hypha::live_compare;

void require (bool ok, const char* message)
{
    if (! ok) { std::cerr << "FAIL: " << message << '\n'; std::abort(); }
}

float noise (std::int64_t index)
{
    auto z = static_cast<std::uint64_t> (index) + 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return (static_cast<float> (z >> 40) / 16777216.0f - 0.5f) * 0.2f;
}

constexpr std::int64_t lag = 1024;
constexpr std::int64_t frames = 8192;

// POST is `content` at n; PRE's window starts `lag` before POST and runs `d` samples ahead of it.
template <typename Content>
OffsetEstimate estimate (Content content, std::int64_t d, float postScale = 1.0f)
{
    std::vector<float> post (static_cast<std::size_t> (frames)), pre (static_cast<std::size_t> (frames + 2 * lag));
    for (std::int64_t n = 0; n < frames; ++n)
        post[static_cast<std::size_t> (n)] = postScale * content (n);
    for (std::int64_t i = 0; i < frames + 2 * lag; ++i)
        pre[static_cast<std::size_t> (i)] = content (i - lag + d);
    return estimateOffset (post, pre, lag);
}
}

// An I/O insert between PRE and POST: POST at the hardware buffer against PRE's 1024-frame ring.
// K is what the positions say; the audio arrives later, which the footer reports and the host's
// H/W Insert Delay removes. MATCH and the estimate read the same windows through the same K.
static void chunkedPostKeepsItsWindows()
{
    using namespace aax_chunk_test;
    const struct { int frames; std::int64_t k, contentK, lag; } cases[] = {
        { 256, -512, 512, -1024 }, // H/W Insert Delay 0: the footer says PRE is 21.33 ms early
        { 256, 512, 512, 0 },      // H/W Insert Delay 21.33 ms: aligned
        { 512, 0, 1024, -1024 },
        { 512, 1024, 1024, 0 },
    };
    for (const auto& c : cases)
    {
        Options options;
        options.postFrames = c.frames; options.k = c.k;
        options.postCarriesPre = true; options.contentK = c.contentK;
        Chain chain (options);
        chain.run (200);
        require (chain.wrongAddress == 0 && chain.wrongPcm == 0 && chain.dropouts == 0, "PRE stays on while the windows fill");
        const auto offset = measureOffset (chain.sharedRing(), chain.postRenderer());
        std::printf ("chunked POST %d: K %lld -> offset %lld (peak %.3f)\n", c.frames,
                     static_cast<long long> (c.k), static_cast<long long> (offset.lagFrames), offset.peak);
        require (offset.determined && offset.lagFrames == c.lag && offset.clockK == c.k && offset.blockFrames == c.frames,
                 "the estimate reads PRE through K across block lengths");
        const auto match = computeMatch (chain.sharedRing(), chain.postRenderer(), 48000);
        require (match.ok() && match.seconds >= 3.0, "MATCH reads a contiguous window across block lengths");
        // The audition's read position stays out of the estimate: PRE read later reports the same
        // lag through the same K, so the value never chases itself.
        chain.align (alignValue (c.lag));
        chain.run (60);
        const auto again = measureOffset (chain.sharedRing(), chain.postRenderer());
        require (again.determined && again.lagFrames == c.lag && again.clockK == c.k, "alignment does not move the estimate");
        require (chain.wrongAddress == 0 && chain.wrongPcm == 0, "PRE is read at K plus the value");
    }
}

// A chain delay the host does not compensate, beyond the +/-170 ms fine search: a linear-phase EQ
// at high oversampling, PRE early or late by up to two seconds. The wide search proposes a center
// from the history both sides hold; the fine search there finds the delay to the sample. Before
// enough history exists it proposes nothing, and it never reads outside PRE's run or ring.
static void wideDelaysAreFound()
{
    using namespace aax_chunk_test;
    for (const std::int64_t delay : { std::int64_t (4096), std::int64_t (16384), std::int64_t (32768), std::int64_t (96000) })
        for (const bool early : { true, false })
        {
            Options options;
            options.k = 512; options.postCarriesPre = true;
            options.contentK = early ? 512 + delay : 512 - delay;
            Chain chain (options);
            chain.run (40);
            require (! searchWideOffset (chain.sharedRing(), chain.postRenderer()).found, "too little history proposes nothing");
            chain.run (200);
            const auto lag = early ? -delay : delay;
            const auto fine = measureOffset (chain.sharedRing(), chain.postRenderer());
            require (delay < offsetSearchFrames ? offsetCanVote (fine) && fine.lagFrames == lag : ! offsetCanVote (fine),
                     "the fine search alone reaches only +/-170 ms");
            const auto wide = searchWideOffset (chain.sharedRing(), chain.postRenderer());
            std::printf ("wide delay %s %lld: center %lld (peak %.3f, dominance %.1f)\n", early ? "early" : "late",
                         static_cast<long long> (delay), static_cast<long long> (wide.lagFrames), wide.peak, wide.dominance);
            require (wide.found && std::llabs (wide.lagFrames - lag) <= 32, "the wide search proposes the delay");
            auto there = measureOffset (chain.sharedRing(), chain.postRenderer(), wide.lagFrames);
            there.sampleRate = 48000;
            require (offsetCanVote (there) && there.lagFrames == lag && there.window.center == wide.lagFrames,
                     "the fine search at that center finds it to the sample");
        }
    // Exchanged channels (independent stereo through an L/R swap) have no peak channel by channel:
    // each POST channel against PRE's other one finds a two-second delay either way. Channels delayed
    // differently by comparable, independent material contradict each other: no center, never one
    // channel's delay for both, also while the history reaches only the nearer one.
    for (const bool early : { true, false })
    {
        Options options;
        options.k = 512; options.postCarriesPre = true; options.swapChannels = true;
        options.contentK = early ? 512 + 96000 : 512 - 96000;
        Chain chain (options);
        chain.run (240);
        const auto started = std::chrono::steady_clock::now();
        const auto wide = searchWideOffset (chain.sharedRing(), chain.postRenderer());
        const auto elapsed = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - started).count();
        const auto lag = early ? -96000 : 96000;
        std::printf ("wide swapped %s: center %lld (peak %.3f, dominance %.1f) in %.1f ms\n", early ? "early" : "late",
                     static_cast<long long> (wide.lagFrames), wide.peak, wide.dominance, elapsed);
        require (wide.found && std::llabs (wide.lagFrames - lag) <= 32, "the crossed pairs find exchanged channels");
        auto there = measureOffset (chain.sharedRing(), chain.postRenderer(), wide.lagFrames);
        there.sampleRate = 48000;
        require (offsetCanVote (there) && there.lagFrames == lag, "the fine search there finds them to the sample");
    }
    for (const std::int64_t first : { std::int64_t (32768), std::int64_t (96000) })
    {
        Options options;
        options.k = 512; options.postCarriesPre = true;
        options.contentK = 512 + first;
        options.rightContentShift = 128768 - 2 * first; // the other channel at 96000 or 32768
        Chain chain (options);
        for (const int chunks : { 110, 130, 170 }) // about 2.3 s of history, 5.1 s, then past the full 8 s reach
        {
            chain.run (chunks);
            const auto wide = searchWideOffset (chain.sharedRing(), chain.postRenderer());
            std::printf ("wide contradictory channels %lld/%lld after %d chunks: found %d (center %lld)\n",
                         static_cast<long long> (first), static_cast<long long> (128768 - first), chunks,
                         wide.found ? 1 : 0, static_cast<long long> (wide.lagFrames));
            require (! wide.found, "channels delayed differently propose no center");
        }
    }
    // Correlated stereo (PRE's right is its left 128 samples later, a spaced pair): the straight pairs
    // agree on two seconds; the crossed pairs and the sum peak about 128 away, explained by PRE's own
    // channels, never a contradiction.
    for (const bool early : { true, false })
    {
        Options options;
        options.k = 512; options.postCarriesPre = true; options.preRightFromLeft = 128;
        options.contentK = early ? 512 + 96000 : 512 - 96000;
        Chain chain (options);
        chain.run (240);
        const auto wide = searchWideOffset (chain.sharedRing(), chain.postRenderer());
        const auto lag = early ? -96000 : 96000;
        std::printf ("wide correlated stereo %s: found %d center %lld\n", early ? "early" : "late", wide.found ? 1 : 0,
                     static_cast<long long> (wide.lagFrames));
        require (wide.found && std::llabs (wide.lagFrames - lag) <= 32, "correlated stereo finds its delay");
        auto there = measureOffset (chain.sharedRing(), chain.postRenderer(), wide.lagFrames);
        there.sampleRate = 48000;
        require (offsetCanVote (there) && there.lagFrames == lag, "the fine search there finds it to the sample");
    }
    // PRE's right is silent and POST's right carries an offset: that channel never informs. It holds
    // the proposal back only while the history is shorter than the full reach (its delay might not be
    // reachable yet); then the left channel's two seconds are proposed.
    {
        Options options;
        options.k = 512; options.postCarriesPre = true; options.preRightSilent = true; options.postRightDc = 0.01f;
        options.contentK = 512 + 96000;
        Chain chain (options);
        chain.run (240); // about 5.1 s
        require (! searchWideOffset (chain.sharedRing(), chain.postRenderer()).found,
                 "an uninformative channel waits while the history is short of the full reach");
        chain.run (170); // about 8.7 s
        const auto wide = searchWideOffset (chain.sharedRing(), chain.postRenderer());
        std::printf ("wide uninformative right: found %d center %lld\n", wide.found ? 1 : 0, static_cast<long long> (wide.lagFrames));
        require (wide.found && std::llabs (wide.lagFrames + 96000) <= 32, "at the full reach the informative channel proposes");
        auto there = measureOffset (chain.sharedRing(), chain.postRenderer(), wide.lagFrames);
        there.sampleRate = 48000;
        require (offsetCanVote (there) && there.lagFrames == -96000, "the fine search there finds it to the sample");
    }
}

namespace hypha::tests
{
// A loud passage followed by digital silence: the wide search's running sums must return to exact
// zero, not keep the rounding of the loud window.
static void silenceAfterLoudIsExactZero()
{
    for (const int rate : { 44100, 48000, 88200, 96000, 176400, 192000 })
    {
        const int factor = static_cast<int> (std::lround (rate / 3000.0));
        const std::size_t loud = 4096, quiet = 4096, silent = 4096;
        std::vector<float> stereo ((loud + quiet + silent) * 2, 0.0f);
        for (std::size_t i = 0; i < loud + quiet; ++i)
        {
            const auto x = (i < loud ? 0.8 : 1.0e-8) * std::sin (2.0 * std::acos (-1.0) * 1000.0 * static_cast<double> (i) / rate);
            stereo[i * 2] = stereo[i * 2 + 1] = static_cast<float> (x);
        }
        const auto out = decimate (stereo, 0, factor);
        // From here on both box windows hold zeros only.
        const auto first = (loud + quiet + 2 * static_cast<std::size_t> (factor)) / static_cast<std::size_t> (factor);
        for (std::size_t i = first; i < out.size(); ++i)
            require (std::fpclassify (out[i]) == FP_ZERO, "digital silence after a loud passage decimates to exact zero");
    }
}

void verifyLiveCompareOffset()
{
    defect_alignment_diagnostics::stagedContentDelay (defect_alignment_diagnostics::delay215, require);
    defect_alignment_diagnostics::stagedContentDelay (120000, require);
    defect_alignment_diagnostics::coarseCallbackMatrix (require);
    silenceAfterLoudIsExactZero();
    chunkedPostKeepsItsWindows();
    wideDelaysAreFound();
    const auto broadband = [] (std::int64_t n) { return noise (n); };
    for (const std::int64_t d : { std::int64_t (0), std::int64_t (240), std::int64_t (-700), std::int64_t (900) })
    {
        const auto e = estimate (broadband, d);
        std::printf ("offset: PRE ahead by %lld -> lag %lld (peak %.3f, dominance %.1f)\n",
                     static_cast<long long> (d), static_cast<long long> (e.lagFrames), e.peak, e.dominance);
        require (e.determined && e.lagFrames == -d, "a delayed copy is found to the sample");
    }

    // A zero-phase EQ, a level change and a polarity inversion keep the peak at the mapping.
    const auto smoothed = [] (std::int64_t n) { return 0.25f * noise (n - 1) + 0.5f * noise (n) + 0.25f * noise (n + 1); };
    std::vector<float> post (static_cast<std::size_t> (frames)), pre (static_cast<std::size_t> (frames + 2 * lag));
    for (std::int64_t n = 0; n < frames; ++n)
        post[static_cast<std::size_t> (n)] = -0.3f * smoothed (n);
    for (std::int64_t i = 0; i < frames + 2 * lag; ++i)
        pre[static_cast<std::size_t> (i)] = noise (i - lag);
    const auto processed = estimateOffset (post, pre, lag);
    require (processed.determined && processed.lagFrames == 0, "EQ, level and polarity do not move the peak");

    // The actual content estimator sees each level change (including mute). A delayed
    // positive control makes this falsifiable; timing-only fixtures cannot test this boundary.
    OffsetMonitor knob;
    for (const float gain : { 0.5f, 0.5f, 0.25f, 0.0f, 0.8f, 0.8f })
    {
        for (std::int64_t n = 0; n < frames; ++n) post[static_cast<std::size_t> (n)] = gain * noise (n);
        auto e = estimateOffset (post, pre, lag); e.sampleRate = 48000;
        require (gain == 0.0f ? !e.determined : offsetCanVote (e), "mute removes content proof; level changes retain strong proof");
        require (!knob.observe (e, false).jumped, "level, fader and mute cannot manufacture a delay change");
    }
    for (int n = 0; n < 2; ++n)
    {
        for (std::int64_t i = 0; i < frames; ++i) post[static_cast<std::size_t> (i)] = 0.8f * noise (i - 120);
        auto e = estimateOffset (post, pre, lag); e.sampleRate = 48000;
        require (offsetCanVote (e), "changed-delay positive control is strong");
        require (knob.observe (e, false).jumped == (n == 1), "real delay change requires two content windows");
    }

    // A memoryless hard clip can broaden or weaken a music-like peak. It cannot be delay
    // proof just because the display estimator picked a lag. These fixtures contain no track
    // recording: coloured deterministic noise, amplitude modulation and transient bursts.
    int clippedCases = 0;
    for (const double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (const float ceiling : { 0.04f, 0.008f, 0.001f })
        {
            OffsetMonitor monitor;
            for (int window = 0; window < 6; ++window)
            {
                const auto content = [window] (std::int64_t n) {
                    n += window * frames;
                    return (noise (n) + noise (n - 1) * 0.7f + noise (n - 2) * 0.4f)
                        * (0.6f + 0.4f * std::sin (static_cast<float> (n) * 0.003f));
                };
                for (std::int64_t n = 0; n < frames; ++n)
                    post[static_cast<std::size_t> (n)] = std::clamp (content (n), -ceiling, ceiling);
                for (std::int64_t n = 0; n < frames + 2 * lag; ++n)
                    pre[static_cast<std::size_t> (n)] = content (n - lag);
                auto e = estimateOffset (post, pre, lag); e.sampleRate = rate;
                require (! monitor.observe (e, false).jumped, "changing clipped content never holds without a delay change");
            }
            ++clippedCases;
        }
    // Genuine latency changes remain visible through hard clipping when the peak is strong.
    OffsetMonitor delayedClip;
    for (const std::int64_t delay : { 0, 0, 120, 120 })
    {
        for (std::int64_t n = 0; n < frames; ++n)
            post[static_cast<std::size_t> (n)] = std::clamp (noise (n - delay), -0.03f, 0.03f);
        for (std::int64_t n = 0; n < frames + 2 * lag; ++n)
            pre[static_cast<std::size_t> (n)] = noise (n - lag);
        auto e = estimateOffset (post, pre, lag); e.sampleRate = 96000;
        const auto step = delayedClip.observe (e, false);
        if (delay == 120 && step.settled)
            require (step.jumped, "a known clipped delay still holds with strong evidence");
        require (offsetCanVote (e), "the delayed clip positive control retains a strong peak");
    }
    std::printf ("Clipped offset: PASS %d rate/clip cases (6 windows each) + known delay\n", clippedCases);

    // Nothing to say: silence, a pure tone (every period looks alike), an echo as strong as the direct.
    require (! estimate ([] (std::int64_t) { return 0.0f; }, 0).determined, "silence is undetermined");
    const auto tone = estimate ([] (std::int64_t n) { return static_cast<float> (0.3 * std::sin (2.0 * 3.14159265358979323846 * static_cast<double> (n % 48) / 48.0)); }, 300);
    std::printf ("offset: pure tone -> determined %d, lag %lld (peak %.3f, dominance %.2f)\n", tone.determined ? 1 : 0,
                 static_cast<long long> (tone.lagFrames), tone.peak, tone.dominance);
    require (tone.determined && tone.verifySamples, "a repeating tone requires a check of every output block");
    const auto toneAt = [] (std::int64_t n) { return static_cast<float> (0.3 * std::sin (2.0 * 3.14159265358979323846 * static_cast<double> (n % 48 + 48) / 48.0)); };
    for (std::int64_t n = 0; n < frames; ++n)
        post[static_cast<std::size_t> (n)] = -0.5f * toneAt (n);
    for (std::int64_t i = 0; i < frames + 2 * lag; ++i)
        pre[static_cast<std::size_t> (i)] = toneAt (i - lag);
    const auto inverted = estimateOffset (post, pre, lag);
    require (inverted.determined && inverted.verifySamples && inverted.lagFrames == 0,
             "polarity does not move a repeating tone half a period away from the mapping");
    const auto echo = [] (std::int64_t n) { return noise (n) + noise (n - 500); };
    for (std::int64_t n = 0; n < frames; ++n)
        post[static_cast<std::size_t> (n)] = echo (n);
    for (std::int64_t i = 0; i < frames + 2 * lag; ++i)
        pre[static_cast<std::size_t> (i)] = noise (i - lag);
    const auto echoed = estimateOffset (post, pre, lag);
    require (! echoed.determined || echoed.lagFrames == 0 || echoed.lagFrames == 500,
             "an echo never claims an offset it does not have");

    // The product window: a 32768-frame window and a +/-8192 search on the message thread.
    std::vector<float> longPost (static_cast<std::size_t> (offsetWindowFrames));
    std::vector<float> longPre (static_cast<std::size_t> (offsetWindowFrames + 2 * offsetSearchFrames));
    for (std::int64_t n = 0; n < offsetWindowFrames; ++n)
        longPost[static_cast<std::size_t> (n)] = noise (n);
    for (std::int64_t i = 0; i < offsetWindowFrames + 2 * offsetSearchFrames; ++i)
        longPre[static_cast<std::size_t> (i)] = noise (i - offsetSearchFrames + 4096);
    const auto started = std::chrono::steady_clock::now();
    const auto full = estimateOffset (longPost, longPre, offsetSearchFrames);
    const auto elapsed = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - started).count();
    std::printf ("offset: product window -> lag %lld in %.1f ms\n", static_cast<long long> (full.lagFrames), elapsed);
    require (full.determined && full.lagFrames == -4096, "the product window finds 85 ms at 48 kHz");

    // EQ, a saturating limiter and -100 dBFS dither between PRE and POST (Pro Tools EQ and Maxim,
    // or outboard): a held chord leaves most bins nearly empty and the chain's noise fills them, so
    // no window votes. INV-LC28 bounds the wait for this instead of holding POST.
    const auto chord = [] (std::int64_t n) {
        const double t = static_cast<double> (n) / 48000.0, pi = 3.14159265358979323846;
        double sum = 0.0; int partial = 0;
        for (const double hz : { 110.0, 164.81, 220.0, 277.18, 329.63, 440.0 })
            sum += std::sin (2.0 * pi * hz * t + partial++);
        return static_cast<float> (0.05 * sum * (0.75 + 0.25 * std::sin (2.0 * pi * 1.3 * t)));
    };
    for (const bool limited : { false, true })
        for (std::int64_t start = 1068544; start < 1068544 + 4 * 48000; start += 48000)
        {
            for (std::int64_t n = 0; n < offsetWindowFrames; ++n)
            {
                const auto at = start + n;
                const double eq = 0.6 * chord (at) + 0.4 * chord (at - 1);
                longPost[static_cast<std::size_t> (n)] = limited
                    ? static_cast<float> (std::tanh (4.0 * eq) / 4.0 + 1.0e-5 * noise (at + 7777777)) : 0.5f * chord (at);
            }
            for (std::int64_t i = 0; i < offsetWindowFrames + 2 * offsetSearchFrames; ++i)
                longPre[static_cast<std::size_t> (i)] = chord (start + i - offsetSearchFrames);
            auto e = estimateOffset (longPost, longPre, offsetSearchFrames); e.sampleRate = 48000;
            require (limited ? !offsetCanVote (e) : offsetCanVote (e) && e.lagFrames == 0,
                     "a limiter chain confirms no position; the same music unprocessed is found");
            require (e.narrow == limited, "the chord after the chain is a narrow window, not ambiguity");
        }

    // Bass-heavy music through a seven-band EQ (6 and 12 dB) and a brickwall limiter (7 to 11 dB of
    // gain reduction, with and without lookahead). Unprocessed, these windows are narrow: their
    // position comes from the full-window sample check (agreement 1). After the chain none is a
    // scaled copy, yet the strong peak of the rest of the spectrum finds the position, also with PRE
    // 10 ms early or late. Unrelated music in the same chain never votes.
    using hypha::tests::chain_music::Chain;
    const std::int64_t from = 1068544;
    const auto window = [&] (const std::vector<float>& x, std::int64_t at, std::int64_t frames)
    {
        std::vector<float> mono (static_cast<std::size_t> (frames));
        for (std::int64_t n = 0; n < frames; ++n)
            mono[static_cast<std::size_t> (n)] = x[static_cast<std::size_t> ((at - from + n) * 2)];
        return mono;
    };
    for (const Chain chain : { Chain { 0.0, 0.0, 0 }, Chain { 6.0, 12.0, 240 }, Chain { 12.0, 12.0, 240 }, Chain { -12.0, 14.0, 0 } })
    {
        const auto music = hypha::tests::chain_music::render (from, 6 * 48000, chain);
        for (std::int64_t start = from + 48000; start < from + 4 * 48000; start += 48000)
        {
            const auto post = window (music.post, start, offsetWindowFrames);
            const auto pre = [&] (std::int64_t d)
            { return window (music.pre, start - offsetSearchFrames + d, offsetWindowFrames + 2 * offsetSearchFrames); };
            for (const std::int64_t d : { std::int64_t (0), std::int64_t (480), std::int64_t (-480) })
            {
                auto e = estimateOffset (post, pre (d), offsetSearchFrames);
                e.sampleRate = 48000;
                require (offsetCanVote (e) && e.lagFrames == -d && ! e.verifySamples, "the chain keeps the position to the sample");
                require (chain.eqDb == 0.0 ? e.peak >= 1.0 : e.peak < 1.0,
                         "unprocessed it is a narrow window's sample match; after the chain, a spectral peak");
            }
            auto unrelated = estimateOffset (post, pre (101111), offsetSearchFrames);
            unrelated.sampleRate = 48000;
            require (! offsetCanVote (unrelated), "unrelated music never votes");
        }
    }
    std::printf ("live compare offset: all checks passed\n");
}
}
