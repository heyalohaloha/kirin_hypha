#include "AppCompareRefFixture.h"

namespace
{
// Sample n of a fresh App stream over A: A for the 5 ms delay, a 5 ms linear crossfade, then the App.
float joined (float a, float x, int n)
{
    const double share = n < 240 ? 0.0 : (n - 240) / 240.0;
    return share >= 1 ? x : static_cast<float> (a + ((n < 240 ? 0.0 : x) - static_cast<double> (a)) * share);
}

// Ten 64-frame callbacks of a fresh stream: every sample on that line, so nothing older is in it.
template<class Send, class Render>
bool joins (Send send, Render render, std::array<float, 64>& l, std::array<float, 64>& r, float x)
{
    for (int block = 0; block < 10; ++block)
    {
        l.fill (0.75f); r.fill (-0.75f);
        if (! send() || ! render()) return false;
        for (int i = 0; i < 64; ++i)
            if (l[static_cast<size_t> (i)] != joined (0.75f, x, block * 64 + i)
                || r[static_cast<size_t> (i)] != joined (-0.75f, -x, block * 64 + i)) return false;
    }
    return true;
}
}

int main()
{
    namespace f = hypha::tests::app_ref;
    using R = hypha::app_compare::RefOutput;
    constexpr R::Callback ordinary {true, false, false, false, false, 0};
    // A native write must replace even a DAW sample that rounds to float zero, through the
    // entire gap and the silent part of the next delay line. No real-time clock or host is needed.
    for (auto rate : { 44100u, 48000u })
    {
        R route {true};
        std::uint64_t now = 100, seq = 0;
        if (! f::arm (route, now, rate)) return 44;
        route.select (true);
        std::array<float, f::frames> left {}, right {};
        float* out[] { left.data(), right.data() };
        const int delay = rate == 44100 ? 220 : 240;
        constexpr int missingBlocks = 6;
        for (int block = -10; block < missingBlocks + 10; ++block)
        {
            const bool gap = block >= 0 && block < missingBlocks;
            if (! gap)
            {
                const auto first = seq * f::frames;
                if (! f::pushSized (route, ++seq, first, now, f::frames, 0x3e800000, 0xbf000000,
                                    false, false, false, rate)) return 45;
            }
            left.fill (-.125f); right.fill (.125f);
            R::NativeWrite write;
            // Recovery uses a silent base while the delay fills and the App fades back in. Until the App is
            // whole again the output still counts as silenced: nothing on screen may say the DAW is heard.
            const int recovered = (block - missingBlocks) * f::frames;
            const bool silenced = block >= 0 && recovered + f::frames - 1 < 2 * delay;
            if (! route.render (out, 2, f::frames, rate, now, ordinary, [] {}, nullptr, &write)
                || write.wrote == gap || route.outputSilenced() != silenced
                || ! route.authorizeNative (write, [&] { return now; })) return 46;
            if (write.fromSilence != (block >= 0 && recovered <= 2 * delay)) return 47;
            if (gap)
                for (int i = 0; i < f::frames; ++i)
                    if (! f::gapTail (left[i], right[i], block * f::frames + i, rate)) return 48;
            if (recovered >= 0)
                for (int i = 0; i < f::frames && recovered + i <= delay; ++i)
                    if (left[i] != 0.f || right[i] != 0.f) return 49;
            now += 1'000'000'000ull * f::frames / rate;
        }
    }
    for (int mode = 0; mode < 3; ++mode)
    {
        R route {true};
        std::uint64_t now = 100;
        if (! f::arm (route, now)) return 20;
        route.select (true);
        std::array<float, 64> left {}, right {};
        float* out[] { left.data(), right.data() };
        std::uint64_t seq = 1, first = 0;
        const auto push = [&] (std::uint32_t count) { const auto at = first; first += count; return f::pushSized (route, seq++, at, ++now, count); };
        for (int i = 0; i < 10; ++i) // past the delay line: the App is heard
            if (! push (64) || ! route.render (out, 2, 64, 48000, ++now, ordinary, [] {})) return 21;
        if (! push (128) || ! route.render (out, 2, 64, 48000, ++now, ordinary, [] {}) || ! push (64)) return 21;
        // Both the unread half-packet and the queued packet must be discarded.
        if (mode == 2)
        {
            route.noteHostBlockWithoutApp();
            route.discardQueuedAudio (++now);
        }
        else
        {
            auto blocked = ordinary;
            blocked.offline = mode == 0;
            blocked.bypassed = mode == 1;
            if (route.render (nullptr, 2, 0, 48000, ++now, blocked, [] {})) return 22;
        }
        left.fill (0.75f); right.fill (-0.75f);
        const float* input[] { left.data(), right.data() };
        route.noteDAW (input, 2, 64, true);
        route.noteDAW (nullptr, 2, 0, true);
        if (! route.dawSignal()) return 28;
        route.noteDAW (nullptr, 2, 0, false);
        if (route.dawSignal()) return 29;
        // The App is still the choice in all three. A zero-frame flush wrote nothing, so the App's own last 5 ms fade
        // away. In mode 2 the DAW had the output: it is the one that fades. Then silence, for as long as it takes.
        if (route.observedOutputEpoch()) return 23;
        float last = mode == 2 ? 0.75f : 0.126f;
        for (int block = 0; block < 12; ++block)
        {
            left.fill (0.75f); right.fill (-0.75f);
            R::NativeWrite write;
            if (! route.render (out, 2, 64, 48000, ++now, ordinary, [] {}, nullptr, &write)
                || ! write.fromSilence || write.wrote || ! route.outputSilenced()) return 23;
            for (int i = 0; i < 64; ++i)
            {
                if (left[i] < 0.f || left[i] > last || (block > 4 && left[i] != 0.f)) return 43;
                last = std::max (left[i], 0.f);
            }
        }
        if (! push (64) || ! route.render (out, 2, 64, 48000, ++now, ordinary, [] {})) return 24;
    }
    // Run FX when stopped can be off. Both selections can land between
    // callbacks, with a tail, a queued packet or a partially assembled block.
    for (const bool byIntent : {false, true})
    for (int held : {32, 64, 128})
    {
        R route {true};
        std::uint64_t now = 100;
        if (! f::arm (route, now)) return 30;
        route.select (true);
        std::array<float, 64> l {}, r {};
        float* out[] {l.data(), r.data()};
        auto render = [&] { return route.render (out, 2, 64, 48000, ++now, ordinary, [] {}); };
        if (! f::pushSized (route, 1, 0, ++now, held)
            || (held != 64 && render() != (held == 128))) return 31;
        if (byIntent) { route.chooseApp (false); route.chooseApp (true); }
        else { route.select (false); route.select (true); }
        if (route.observedOutputEpoch() || route.matchPercent() != 100) return 32;
        const auto expected = 0.125f * static_cast<float> (std::pow (10.0, -6.0 * 0.05));
        std::uint64_t sequence = 2, first = static_cast<std::uint64_t> (held);
        const auto more = [&] {
            const auto at = first; first += 64;
            return f::pushSized (route, sequence++, at, ++now, 64, 0x3e000000, 0xbe000000);
        };
        // What an earlier render had in the delay line never made a sound, so nothing of it may appear.
        if (! joins (more, render, l, r, expected)) return 34;
        for (int i = 0; i < 4; ++i) (void) render(); // the App ran out: 5 ms fading away
        l.fill (0.75f); r.fill (-0.75f);
        if (! render() || ! route.outputSilenced() || route.observedOutputEpoch()) return 35;
        for (int i = 0; i < 64; ++i) if (l[i] != 0.f || r[i] != 0.f) return 42;
    }
    // Switch after assembly and just before the final output check. Retire 63
    // old packets and retain the one that arrives after the new selection.
    {
        R route {true};
        std::uint64_t now = 100;
        if (! f::arm (route, now)) return 36;
        route.select (true);
        std::array<float, 64> l {}, r {};
        float* out[] {l.data(), r.data()};
        for (int i = 0; i < 64; ++i)
            if (! f::pushSized (route, i + 1, i * 64, ++now, 64)) return 37;
        l.fill (0.75f); r.fill (-0.75f);
        bool submitted = false;
        if (route.render (out, 2, 64, 48000, ++now, ordinary, [&] {
                route.select (false);
                route.select (true);
                submitted = f::pushSized (route, 65, 4096, ++now, 64, 0x3e000000, 0xbe000000);
            }) || ! submitted || route.observedOutputEpoch()) return 38;
        for (int i = 0; i < 64; ++i)
            if (l[i] != 0.75f || r[i] != -0.75f) return 39;
        const auto expected = 0.125f * static_cast<float> (std::pow (10.0, -6.0 * 0.05));
        std::uint64_t sequence = 66, first = 4160;
        bool queued = true; // the packet submitted above is the first to play
        const auto more = [&] {
            if (queued) { queued = false; return true; }
            const auto at = first; first += 64;
            return f::pushSized (route, sequence++, at, ++now, 64, 0x3e000000, 0xbe000000);
        };
        const auto render = [&] { return route.render (out, 2, 64, 48000, ++now, ordinary, [] {}); };
        if (! joins (more, render, l, r, expected)) return 41;
    }
    // A parameter flush between every pair of packets must not restart
    // the one-second quiet interval or leave an audible-output witness.
    {
        R route {true};
        std::uint64_t now = 100;
        if (! f::arm (route, now)) return 26;
        route.select (true);
        std::array<float, 128> l {}, r {};
        float* out[] { l.data(), r.data() };
        for (unsigned i = 0; i < 375; ++i)
        {
            if (route.render (out, 2, 0, 48000, ++now, ordinary, [] {}) || route.observedOutputEpoch()
                || ! f::pushSized (route, i + 1, 128 * i, ++now, 128, 0, 0)
                || ! route.render (out, 2, 128, 48000, ++now, ordinary, [] {})
                || route.appSignal() != (i < 374)) return 27;
        }
    }
    // Exercise the real route and reader with a published -6 dB match. The
    // prior tail must not join the new stream even if its timestamp is fresh.
    for (const auto pause : { hypha::app_compare::RefBlockReader::packetSlots + 2u, 3750u })
    for (bool tail : { false, true })
    {
        R route {true};
        std::uint64_t now = 100, seq = 0;
        if (! route.armQuiescent ({ f::identity, 48000, 1, f::stereo, 200000000, true }, f::epoch)
            || ! f::state (route, f::wire::State::audioValid, now)) return 10;
        route.publishMatch (hypha::app_compare::planMatch ({ -23, -12, 100, 100, f::epoch },
                                                            { -17, -6, 100, 100, f::epoch }, f::epoch));
        route.select (true);
        std::array<float, 64> l {}, r {};
        const std::array<float*, 2> channels { l.data(), r.data() };
        const auto send = [&] (std::uint32_t left, std::uint32_t right) {
            const auto first = seq * 128;
            now += 2666667; // 128 at 48 kHz; 3750 packets model a ten-second pause
            return f::pushSized (route, ++seq, first, now, 128, left, right);
        };
        const auto render = [&] {
            return route.render (channels.data(), 2, 64, 48000, now, ordinary, [] {});
        };
        for (int i = 0; tail && i < 5; ++i) // past the delay line and its fade: the App is heard, half a packet stays held
            if (! send (0x3e800000, 0xbf000000) || ! render() || (i < 4 && ! render())) return 11;
        for (unsigned i = 0; i < pause; ++i)
            if (! send (0x3e800000, 0xbf000000)) return 12;
        l.fill (0.75f); r.fill (0.875f);
        // Disallow the held tail, then acknowledge the drain without playing. What was heard fades in 5 ms, then silence.
        for (int i = 0; i < (tail ? 6 : 1); ++i)
            if (render() != tail || route.outputSilenced() != tail || route.observedOutputEpoch() || ! route.armed()
                || route.matchPercent() != 100 || route.frameExpired()
                || (tail ? l.front() < 0.f || l.front() > 0.126f || r.front() > 0.f : l.front() != 0.75f || r.back() != 0.875f)
                || (tail && i > 3 && (l.front() != 0.f || r.front() != 0.f))) return 13;
        const auto expected = 0.125f * static_cast<float> (std::pow (10.0, -6.0 * 0.05));
        for (int block = 0; block < 10; ++block)
        {
            l.fill (0.75f); r.fill (-0.75f);
            if (! send (0x3e000000, 0xbe000000) || ! render()) return 14;
            for (int i = 0; i < 64; ++i)
                if (l[i] != joined (tail ? 0.f : 0.75f, expected, block * 64 + i)
                    || r[i] != joined (tail ? 0.f : -0.75f, -expected, block * 64 + i)) return 15;
        }
    }
    for (const int frames : {1024, 4096, 8192})
    for (bool burst : {false, true})
    {
        R route {true};
        std::uint64_t now = 100, sequence = 1, first = 0;
        if (! f::arm (route, now)) return 1;
        route.select (true);
        std::array<float, 8193> l {}, r {};
        const std::array<float*, 2> channels {l.data(), r.data()};
        const float gain = static_cast<float> (std::pow (10.0, -6.0 * 0.05));
        if (frames == 8192 && route.render (channels.data(), 2, 8193, 48000, ++now, ordinary, [] {}))
            return 25;
        // Test both a full burst before one callback and split arrival with
        // incomplete callbacks. Each host block spans 8, 32 or 64 packets.
        while (first < static_cast<unsigned> (frames))
        {
            for (int n = 0; n < (burst ? frames / 128 : 4); ++n)
            {
                if (! f::pushSized (route, sequence++, first, ++now, 128, 0, 0, true)) return 2;
                first += 128;
            }
            l.fill (0.75f); r.fill (0.875f);
            const bool ready = first == static_cast<unsigned> (frames);
            // Flush parameters with packets still in the receiver and, in
            // split mode, with a partial host block in the reader as well.
            bool wrote = false;
            if (route.render (channels.data(), 2, 0, 48000, ++now, ordinary, [&] { wrote = true; })
                || wrote || route.observedOutputEpoch() || l.front() != 0.75f || r.back() != 0.875f) return 5;
            if (route.render (channels.data(), 2, frames, 48000, ++now, ordinary, [] {}) != ready) return 3;
            for (int i = 0; i < frames; ++i)
            {
                const auto x = static_cast<float> (i - 239) / 8192.0f * gain; // 240 samples late
                if (l[i] != (ready ? joined (0.75f, x, i) : 0.75f) || r[i] != (ready ? joined (0.875f, -x, i) : 0.875f))
                    return 4;
            }
        }
    }
}
