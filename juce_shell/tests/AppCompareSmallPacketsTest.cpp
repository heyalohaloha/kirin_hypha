#include "AppCompareRefFixture.h"

int main()
{
    namespace f = hypha::tests::app_ref;
    using R = hypha::app_compare::RefOutput;
    constexpr R::Callback ordinary {true, false, false, false, false, 0};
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
