// Included by AppCompareRefOutputTest.cpp: Peak output recovery and rerender cases.
static bool peakLoss()
{
    using namespace hypha::app_compare;
    namespace wire = kirin::app_compare::wire;
    for (const unsigned rate : {44100u, 48000u, 96000u})
    {
        const auto fail = [rate] (int line) {
            std::cerr << "APP peak case " << rate << " Hz, line " << line << '\n';
            return false;
        };
        // Unequal energy per period; verify power weighting, not average dB.
        AppPeakLoss<4096> meter;
        const auto tick = rate / 100;
        meter.configure (rate);
        for (unsigned t = 0; t < 300; ++t)
        {
            for (unsigned i = 0; i < tick; ++i)
                meter.frame (t < 150 ? 4.0 : 1.0, 1., 1., 1., 1., true);
            meter.endBlock (t < 150 ? .8 : 1.);
            if (t < 299 && meter.powerRatio() != 1.f) return fail (__LINE__);
        }
        if (std::abs (meter.powerRatio() - .712f) > 1e-6f) return fail (__LINE__);
        meter.reset();
        for (unsigned t = 0; t < 301; ++t)
        {
            for (unsigned i = 0; i < tick; ++i)
                meter.frame (t == 298 ? 100000.0 : 1.0, 1., 1., 1., 1., true);
            meter.endBlock (t == 298 ? .1 : 1.);
        }
        if (meter.powerRatio() != 1.f) return fail (__LINE__); // one very loud transient
        meter.reset();
        for (unsigned t = 0; t < 300; ++t)
        {
            for (unsigned i = 0; i < tick; ++i) meter.frame (1.0, .8, .8, .8, 1., true);
            meter.endBlock (1.);
        }
        if (meter.powerRatio() != 1.f) return fail (__LINE__); // pre-existing loudness guard alone
        mac::TapWireAdapter sender;
        constexpr unsigned frames = 1024;
        constexpr std::uint64_t epoch = 91;
        sender.identity = {11, 12, epoch, 1};
        sender.clockDomain = sender.tickNumerator = sender.tickDenominator = 1;
        RefOutput route (true);
        if (! route.armQuiescent ({sender.identity, rate, 1, wire::Layout::stereoLR, 100000000}, epoch))
            return fail (__LINE__);
        route.publishMatch (planMatch ({-5, -3, 100, 100, epoch}, {-5, -3, 100, 100, epoch}, epoch));
        std::array<std::uint8_t, mac::TapWireAdapter::maxPacketBytes> bytes {};
        float interleaved[frames * 2] {}, left[frames] {}, right[frames] {};
        float* out[] {left, right};
        const auto feed = [&] (unsigned block, float volume) {
            for (unsigned i = 0; i < frames; ++i)
            {
                const auto v = volume * static_cast<float> (std::sin ((block * frames + i) * (2.0 * std::acos (-1.) * 1000 / rate)));
                interleaved[2 * i] = interleaved[2 * i + 1] = v;
            }
            const auto time = (static_cast<std::uint64_t> (block) * frames * 1000000000 / rate) + 1000;
            const auto size = sender.encode ({{rate, 2}, interleaved, frames, time, epoch}, bytes.data(), bytes.size());
            if (block == 0)
            {
                if (! route.inputFirstApprovedProductFrame (epoch, bytes.data(), size, time + 1)) return fail (__LINE__);
                route.select (true);
            }
            else if (! route.input (bytes.data(), size, time + 1)) return fail (__LINE__);
            if (! route.render (out, 2, frames, rate, time + 2, {true, false, false, false, false, 0}, [] {}))
                return fail (__LINE__);
            for (unsigned i = 0; i < frames; ++i)
                if (left[i] != right[i] || std::abs (left[i]) > .891251f) return fail (__LINE__);
            return true;
        };
        const unsigned blocks = (rate * 4 + frames - 1) / frames;
        for (unsigned j = 0; j < blocks; ++j)
            if (! feed (j, .99f)) return fail (__LINE__);
        if (route.peakShortfallDb (epoch) < .6f || route.peakShortfallDb (epoch) > 3.f
            || route.peakShortfallDb (epoch + 1) != 0.f || route.matchShortfallDb (epoch) != 0.f)
        {
            std::cerr << "loss " << route.peakShortfallDb (epoch)
                      << ", base gap " << route.matchShortfallDb (epoch)
                      << ", limited " << route.monitorLimited() << '\n';
            return fail (__LINE__);
        }
        // A sound that stays on the ceiling: the three values and the reason, one by one.
        if (const auto held = route.lossDisplay (epoch); ! held.peakLossValid || held.reason != AppLimitReason::peak
            || held.peakShortfallDb != route.peakShortfallDb (epoch) || route.lossDisplay (epoch + 1).peakLossValid)
            return fail (__LINE__);
        std::cout << "peak-only display " << rate << " Hz: " << route.peakShortfallDb (epoch) << " dB\n";
        for (unsigned j = blocks; j < 2 * blocks; ++j)
            if (! feed (j, .10f)) return fail (__LINE__);
        if (route.peakShortfallDb (epoch) != 0.f) return fail (__LINE__);
        for (unsigned j = 2 * blocks; j < 3 * blocks; ++j)
            if (! feed (j, .99f)) return fail (__LINE__);
        if (route.peakShortfallDb (epoch) <= .5f) return fail (__LINE__);
        route.select (false);
        route.select (true);
        if (route.peakShortfallDb (epoch) != 0.f || ! feed (3 * blocks, .99f)
            || route.peakShortfallDb (epoch) != 0.f) return fail (__LINE__);
    }
    return true;
}

// A song that never reaches the ceiling, one with a single peak over it, one whose match fell short
// and one that the +10 LU guard holds: what the screen is told in each.
static bool lossReasons()
{
    using namespace hypha::app_compare;
    namespace wire = kirin::app_compare::wire;
    constexpr unsigned rate = 48000, frames = 1024;
    constexpr std::uint64_t epoch = 92;
    struct Scene { float volume, spike; double aLufs, appLufs; bool shortfall; AppLimitReason reason; };
    for (const auto& scene : { Scene { .20f, 0.f, -5, -3, false, AppLimitReason::none },     // under the ceiling
                               Scene { .20f, 1.5f, -5, -3, false, AppLimitReason::none },    // one peak over it
                               Scene { .20f, 0.f, -5, -30, true, AppLimitReason::none },     // the match fell short
                               Scene { .99f, 0.f, -30, -30, false, AppLimitReason::loudness } })
    {
        const auto fail = [&scene] (int line) {
            std::cerr << "APP loss scene " << scene.volume << "/" << scene.spike << ", line " << line << '\n';
            return false;
        };
        mac::TapWireAdapter sender;
        sender.identity = {11, 12, epoch, 1};
        sender.clockDomain = sender.tickNumerator = sender.tickDenominator = 1;
        RefOutput route (true);
        if (! route.armQuiescent ({sender.identity, rate, 1, wire::Layout::stereoLR, 100000000}, epoch))
            return fail (__LINE__);
        const auto plan = planMatch ({scene.aLufs, -3, 100, 100, epoch}, {scene.appLufs, -3, 100, 100, epoch}, epoch);
        route.publishMatch (plan);
        if ((plan.shortfallDb() > 0.5) != scene.shortfall) return fail (__LINE__);
        std::array<std::uint8_t, mac::TapWireAdapter::maxPacketBytes> bytes {};
        float interleaved[frames * 2] {}, left[frames] {}, right[frames] {};
        float* out[] {left, right};
        for (unsigned block = 0; block < (rate * 4 + frames - 1) / frames; ++block)
        {
            for (unsigned i = 0; i < frames; ++i)
                interleaved[2 * i] = interleaved[2 * i + 1] = block == 180 && i == 7 && scene.spike > 0 ? scene.spike
                    : scene.volume * static_cast<float> (std::sin ((block * frames + i) * (2.0 * std::acos (-1.) * 1000 / rate)));
            const auto time = (static_cast<std::uint64_t> (block) * frames * 1000000000 / rate) + 1000;
            const auto size = sender.encode ({{rate, 2}, interleaved, frames, time, epoch}, bytes.data(), bytes.size());
            if (block == 0)
            {
                if (! route.inputFirstApprovedProductFrame (epoch, bytes.data(), size, time + 1)) return fail (__LINE__);
                route.select (true);
            }
            else if (! route.input (bytes.data(), size, time + 1)) return fail (__LINE__);
            if (! route.render (out, 2, frames, rate, time + 2, {true, false, false, false, false, 0}, [] {}))
                return fail (__LINE__);
            if (block == 20 && route.lossDisplay (epoch).peakLossValid) return fail (__LINE__); // not known yet
        }
        const auto seen = route.lossDisplay (epoch);
        if (! seen.peakLossValid) return fail (__LINE__);
        if (seen.peakShortfallDb != 0.f) return fail (__LINE__);
        if (seen.reason != scene.reason) return fail (__LINE__);
        if (std::abs (route.matchShortfallDb (epoch) - static_cast<float> (plan.shortfallDb())) > 1e-5f) return fail (__LINE__);
    }
    return true;
}
