#include "AppCompareRefFixture.h"

int main()
{
    namespace f = hypha::tests::app_ref;
    using R = hypha::app_compare::RefOutput;
    constexpr R::Callback ordinary {true, false, false, false, false, 0};
    // Exercise the real route and reader with a published -6 dB match. The
    // prior tail must not join the new stream even if its timestamp is fresh.
    for (const auto pause : { 34u, 3750u })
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
        if (tail && (! send (0x3e800000, 0xbf000000) || ! render())) return 11;
        for (unsigned i = 0; i < pause; ++i)
            if (! send (0x3e800000, 0xbf000000)) return 12;
        l.fill (0.75f); r.fill (0.875f);
        // Disallow the held tail, then acknowledge the drain without playing.
        for (int i = 0; i < (tail ? 2 : 1); ++i)
            if (render() || route.observedOutputEpoch() || ! route.armed()
                || route.matchPercent() != 100 || route.frameExpired()
                || l.front() != 0.75f || r.back() != 0.875f) return 13;
        if (! send (0x3e000000, 0xbe000000) || ! render()) return 14;
        const auto expected = 0.125f * static_cast<float> (std::pow (10.0, -6.0 * 0.05));
        for (int i = 0; i < 64; ++i)
            if (l[i] != expected || r[i] != -expected) return 15;
    }
    for (const int frames : {1024, 4096})
    for (bool burst : {false, true})
    {
        R route {true};
        std::uint64_t now = 100, sequence = 1, first = 0;
        if (! f::arm (route, now)) return 1;
        route.select (true);
        std::array<float, 4096> l {}, r {};
        const std::array<float*, 2> channels {l.data(), r.data()};
        const float gain = static_cast<float> (std::pow (10.0, -6.0 * 0.05));
        // Test both a full burst before one callback and split arrival with
        // incomplete callbacks. Each host block spans 8 or 32 packets.
        while (first < static_cast<unsigned> (frames))
        {
            for (int n = 0; n < (burst ? frames / 128 : 4); ++n)
            {
                if (! f::pushSized (route, sequence++, first, ++now, 128, 0, 0, true)) return 2;
                first += 128;
            }
            l.fill (0.75f); r.fill (0.875f);
            const bool ready = first == static_cast<unsigned> (frames);
            if (route.render (channels.data(), 2, frames, 48000, ++now, ordinary, [] {}) != ready) return 3;
            for (int i = 0; i < frames; ++i)
            {
                const auto expected = static_cast<float> (i + 1) / 8192.0f * gain;
                if (l[i] != (ready ? expected : 0.75f) || r[i] != (ready ? -expected : 0.875f))
                    return 4;
            }
        }
    }
}
