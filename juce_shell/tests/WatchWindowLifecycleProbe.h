#pragma once
#include "../src/HyphaWatchWindows.h"
#include "kirin_hypha_watch_metadata.h"
#include "../src/HyphaMeterContext.h"

inline bool runWatchWindowLifecycleProbe()
{
    using namespace hypha::watch;
    using hypha::meter_context::MeterContext;
    using hypha::meter_context::watchContextCode;
    static_assert (watchContextCode (MeterContext::trackStem) == 1);
    static_assert (watchContextCode (MeterContext::twoMix) == 2);
    static_assert (watchContextCode (static_cast<MeterContext> (255)) == 0);
    kirin_hypha_watch_set_measurement (nullptr, 1);
    Windows owner;
    const ViewCodes a { 1, 1, 1, 0 };
    const ViewCodes b { 2, 3, 1, 1 };
    const ViewCodes c { 4, 9, 1, 0 };
    const auto first = owner.open (200, a);
    const auto second = owner.open (200, b); // same clock; distinct event order
    const auto third = owner.open (199, c);
    if (first == 0 || second <= first || third <= second || owner.latest().codes != c)
        return false;
    if (!owner.touch (first, 205) || owner.latest().codes != a || owner.latest().cause != Cause::user)
        return false;
    if (!owner.touch (second, 180) || owner.latest().codes != b || owner.latest().touched != 180)
        return false; // backwards wall clock must not reverse the election
    if (!owner.update (third, c, Cause::host, true) || !owner.latest().blind
        || owner.latest().codes != ViewCodes {})
        return false; // hold is global even when the BLIND window is not selected
    if (!owner.close (third) || owner.latest().blind || owner.latest().codes != b)
        return false;
    if (!owner.close (second) || owner.latest().codes != a || owner.latest().cause != Cause::host)
        return false;
    if (owner.touch (second, 222) || owner.close (second) || owner.update (second, b))
        return false; // retired IDs cannot retake focus
    if (!owner.close (first) || owner.latest().opened != 0)
        return false;

    for (const auto roles : { std::array<std::uint8_t, 2>{ KIRIN_CHANNEL_ROLE_CENTRE, 0 },
                              std::array<std::uint8_t, 2>{ KIRIN_CHANNEL_ROLE_LEFT, KIRIN_CHANNEL_ROLE_RIGHT } })
    {
        const auto count = roles[0] == KIRIN_CHANNEL_ROLE_CENTRE ? 1u : 2u;
        auto* engine = kirin_hypha_create (48000, roles.data(), count);
        if (engine == nullptr)
            return false;
        const std::array<std::uint8_t, 4> fixtureName { 'W', '2', 'A', 'B' }; // non NUL-terminated
        for (int i = 0; i != 32; ++i)
            kirin_hypha_watch_set_track (engine, fixtureName.data(), fixtureName.size());
        kirin_hypha_watch_set_track (engine, nullptr, 0);
        for (const auto code : { 1u, 2u, 2u, 0u, 255u })
            kirin_hypha_watch_set_measurement (engine, static_cast<std::uint8_t> (code));
        kirin_hypha_watch_set_link_window (engine, 200, 201, b[0], b[1], b[2], b[3], 1, 0);
        kirin_hypha_watch_set_view (engine, 0, a[0], a[1], a[2], a[3]);
        kirin_hypha_destroy (engine); // Never call a retired pointer.
        kirin_hypha_watch_set_track (nullptr, fixtureName.data(), fixtureName.size());
    }
    return true;
}
