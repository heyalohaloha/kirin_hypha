// Packets split and joined across callbacks come out in their exact order, 5 ms late. A deselected stream hands A
// back through the 5 ms left in the delay line, then A bit for bit. A missing one fades into silence the same way and
// comes back out of it: the DAW is not heard. A partly assembled or older packet is never played afterwards.
bool reblock()
{
    using R = hypha::app_compare::RefOutput;
    namespace f = hypha::tests::app_ref;
    constexpr R::Callback ordinary {true, false, false, false, false, 0};
    constexpr int delay = 240; // 5 ms at 48 kHz, also the length of each crossfade
    R route;
    std::uint64_t now = 100, sequence = 1, first = 0;
    if (! f::arm (route, now)) return false;
    route.select (true);
    const auto put = [&](std::uint32_t n)
    {
        if (! f::pushSized (route, sequence++, first, ++now, n, 0, 0, true)) return false;
        first += n;
        return true;
    };
    const float gain = static_cast<float> (std::pow (10.0, -6.0 * 0.05));
    const auto app = [gain](std::uint64_t at) { return static_cast<float> (at + 1) / 8192.0f * gain; };
    std::array<float, f::frames> l {}, r {};
    std::array<float*, 2> channels {l.data(), r.data()};
    std::uint64_t start = 0, played = 0; // of the running App stream
    float underL = -0.0f, underR = 0.125f; // what the App comes up from: A, or silence after a gap
    const auto render = [&] {
        l.fill (-0.0f); r.fill (0.125f);
        return route.render (channels.data(), 2, f::frames, 48000, ++now, ordinary, [] {});
    };
    const auto untouched = [&] {
        for (int i = 0; i < f::frames; ++i)
            if (l[i] != 0.f || ! std::signbit (l[i]) || r[i] != 0.125f) return false;
        return true;
    };
    const auto blend = [](float a, double b, double share) { return static_cast<float> (a + (b - a) * share); };
    const auto take = [&] {
        if (! render()) return false;
        for (int i = 0; i < f::frames; ++i, ++played)
        {
            const double share = played < delay ? 0.0 : std::min (1.0, static_cast<double> (played - delay) / delay);
            const float x = played < delay ? 0.f : app (start + played - delay);
            if (l[i] != (share >= 1 ? x : blend (underL, x, share))
                || r[i] != (share >= 1 ? -x : blend (underR, -x, share))) return false;
        }
        if (played >= 2 * delay) { underL = -0.0f; underR = 0.125f; }
        return true;
    };
    // The callbacks after the stream stopped: the delay line continues, fading, then only silence, or A.
    const auto leave = [&] (bool chosen) {
        underL = chosen ? 0.f : -0.0f; underR = chosen ? 0.f : 0.125f;
        const auto next = start + played - delay;
        for (int done = 0; done < delay; done += f::frames)
        {
            if (! render()) return false;
            for (int i = 0; i < f::frames; ++i)
            {
                const int at = done + i;
                const double share = at < delay ? 1.0 - static_cast<double> (at) / delay : 0.0;
                const float x = at < delay ? app (next + static_cast<std::uint64_t> (at)) : 0.f;
                if (std::abs (l[i] - blend (underL, x, share)) > 1e-7f
                    || std::abs (r[i] - blend (underR, -x, share)) > 1e-7f) return false;
            }
        }
        played = 0;
        if (! chosen) return ! render() && untouched();
        if (! render() || route.observedOutputEpoch() != 0) return false; // silence is no evidence of the App
        for (int i = 0; i < f::frames; ++i) if (l[i] != 0.f || r[i] != 0.f) return false;
        return true;
    };
    // One packet across two callbacks, two packets in one callback, and uneven sizes.
    for (const std::uint32_t size : { 128u, 32u, 32u, 128u, 96u, 32u, 128u, 128u })
    {
        if (! put (size)) return false;
        while (first - (start + played) >= f::frames) if (! take()) return false;
    }
    if (first != start + played) return false;
    if (! put (32) || ! leave (true)) return false; // a partial underflow
    start = first;
    for (int n = 0; n < 10; ++n) if (! put (64) || ! take()) return false; // no old prefix replayed
    if (! put (128)) return false;
    route.select (false);
    if (! leave (false)) return false;
    route.select (true);
    if (render() || ! untouched()) return false; // a tail cannot survive deselection
    start = first;
    for (int n = 0; n < 10; ++n) if (! put (64) || ! take()) return false;
    if (! put (128) || ! take()) return false;
    now += 100000001;
    return leave (true); // the oldest partial packet expired, never emit it
}
