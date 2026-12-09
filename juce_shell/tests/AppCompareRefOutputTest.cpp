#include "AppCompareRefFixture.h"
#include "../src/app_compare/PostHelperProcessorPort.h"
#include <iostream>

namespace
{
using Snapshot = hypha::app_compare::PostAppSnapshot;
using hypha::app_compare::presentAuthenticatedPostAppSnapshot;
constexpr Snapshot unwitnessed {Snapshot::Phase::listening, {}, 0, true};
constexpr Snapshot claimed {Snapshot::Phase::listening, {}, 7, true};
static_assert(presentAuthenticatedPostAppSnapshot(unwitnessed, true, 0).phase == Snapshot::Phase::hidden);
static_assert(presentAuthenticatedPostAppSnapshot(claimed, false, 7).phase == Snapshot::Phase::matching);
static_assert(presentAuthenticatedPostAppSnapshot(claimed, true, 6).phase == Snapshot::Phase::matching);
static_assert(presentAuthenticatedPostAppSnapshot(claimed, true, 7).phase == Snapshot::Phase::listening);
static_assert(! presentAuthenticatedPostAppSnapshot(claimed, true, 7).aOutputConfirmed);

bool reblock()
{
    using R = hypha::app_compare::RefOutput;
    namespace f = hypha::tests::app_ref;
    constexpr R::Callback ordinary {true, false, false, false, false, 0};
    R route;
    std::uint64_t now = 100, sequence = 1, first = 0;
    if (! f::arm (route, now)) return false;
    route.select (true);
    const auto put = [&](std::uint32_t n, std::uint32_t value)
    {
        if (! f::pushSized (route, sequence++, first, ++now, n, value)) return false;
        first += n;
        return true;
    };
    std::array<float, f::frames> l {}, r {};
    std::array<float*, 2> channels {l.data(), r.data()};
    const auto take = [&](float firstValue, float lastValue, bool positive)
    {
        l.fill (-0.0f); r.fill (0.125f);
        const auto originalL = l, originalR = r;
        const auto didWrite = route.render (channels.data(), 2, f::frames, 48000, ++now,
                                            ordinary, [] {});
        if (didWrite != positive) return false;
        if (! positive)
            return std::memcmp (l.data(), originalL.data(), sizeof l) == 0
                && std::memcmp (r.data(), originalR.data(), sizeof r) == 0;
        const float gain = static_cast<float> (std::pow (10.0, -6.0 * 0.05));
        for (int i = 0; i < f::frames; ++i)
            if (l[i] != (i < f::frames / 2 ? firstValue : lastValue) * gain || r[i] != -0.5f * gain)
                return false;
        return true;
    };
    if (! put (128, 0x3e800000u) || ! take (0.25f, 0.25f, true)
        || ! take (0.25f, 0.25f, true)) return false; // one packet across two callbacks
    if (! put (32, 0x3e800000u) || ! put (32, 0x3e000000u)
        || ! take (0.25f, 0.125f, true)) return false; // two packets, exact order
    if (! put (32, 0x3f000000u) || ! take (0, 0, false)
        || ! put (64, 0x3e000000u) || ! take (0.125f, 0.125f, true))
        return false; // partial underflow never touches A and never replays the old prefix
    if (! put (128, 0x3e800000u) || ! take (0.25f, 0.25f, true)) return false;
    route.select (false);
    if (! take (0, 0, false)) return false;
    route.select (true);
    if (! take (0, 0, false)) return false; // a tail cannot survive deselection
    if (! put (128, 0x3e800000u) || ! take (0.25f, 0.25f, true)) return false;
    now += 100000001;
    return take (0, 0, false); // the oldest partial packet expired, never emit it
}
}

int main()
{
    using namespace hypha;
    namespace fixture = tests::app_ref;
    using S = output_owner::State;
    using R = app_compare::RefOutput;
    constexpr R::Callback ordinary {true, false, false, false, false, 0};
    R route;
    std::uint64_t sequence = 1, now = 100;
    if (! fixture::arm (route, now)) return 1;
    std::array<float, fixture::frames> left {}, right {};
    const std::array<float*, 2> pointers {left.data(), right.data()};
    const auto verify = [&](bool expectE, R::Callback facts, bool revoke = false)
    {
        if (! fixture::push (route, sequence++, ++now)) return false;
        left.fill (-0.0f); right.fill (0.125f);
        const auto l = left, r = right;
        bool before = false;
        const auto rendered = route.render (pointers.data(), 2, fixture::frames, 48000, now, facts,
            [&] { before = true; if (revoke) route.stop(); });
        if (rendered != expectE || before != (expectE || revoke)) return false;
        if (expectE)
        {
            const float gain = static_cast<float> (std::pow (10.0, -6.0 * 0.05));
            for (int i = 0; i < fixture::frames; ++i)
                if (left[i] != 0.25f * gain || right[i] != -0.5f * gain) return false;
            return true;
        }
        return std::memcmp (l.data(), left.data(), sizeof left) == 0
            && std::memcmp (r.data(), right.data(), sizeof right) == 0;
    };
    // Same positive packet, once deselected and once selected; the positive
    // control prevents an always-A implementation from appearing to pass.
    if (! verify (false, ordinary)) return 2;
    route.select (true);
    if (! verify (true, ordinary) || route.observedOutputEpoch() == 0) return 3;
    route.select (false);
    route.select (true);
    if (route.observedOutputEpoch() != 0 || ! verify (true, ordinary)
        || route.observedOutputEpoch() == 0) return 3;
    for (auto blocked : { R::Callback {false, false, false, false, false, 0},
                          R::Callback {true, true, false, false, false, 0},
                          R::Callback {true, false, true, false, false, 0},
                          R::Callback {true, false, false, true, false, 0},
                          R::Callback {true, false, false, false, true, 0},
                          R::Callback {true, false, false, false, false, output_owner::bit (S::recordKeep)},
                          R::Callback {true, false, false, false, false, output_owner::bit (S::localBlind)},
                          R::Callback {true, false, false, false, false, output_owner::bit (S::versionBlind)},
                          R::Callback {true, false, false, false, false, output_owner::bit (S::liveSession)},
                          R::Callback {true, false, false, false, false, output_owner::bit (S::audition)} })
        if (! verify (false, blocked)) return 4;
    if (! verify (false, ordinary, true)) return 5;
    if (! reblock()) return 6;
    std::cout << "REF APP: E positive, bit-identical A fallback, bounded split/merge/underflow/expiry\n";
}
