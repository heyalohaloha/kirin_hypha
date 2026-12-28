#pragma once
// Included by AppCompareRefOutputTest.cpp: every change of what POST plays is a 5 ms crossfade, its join stays under
// -1 dBTP, an App that runs dry is silence and never the DAW, and a broken input ends the comparison back on A.
#include "AppCompareRefFixture.h"
#include "AppHeardChoiceTest.h"
#include <cstring>
#include <iostream>
#include <vector>

namespace hypha::tests::app_ref
{
// 4x, 48-point Hann-windowed sinc, as the meters read it. Only where the filter sees real samples:
// cutting a stream off in the middle of its sound is not a join.
inline double meterPeak (const std::vector<float>& x)
{
    const double pi = std::acos (-1.0);
    double taps[48], top = 0;
    for (int j = 0; j < 48; ++j)
        taps[j] = (0.5 - 0.5 * std::cos (2 * pi * j / 48)) * (j == 24 ? 1.0 : std::sin ((j - 24) * pi / 4) / ((j - 24) * pi / 4));
    for (int i = 11; i < static_cast<int> (x.size()); ++i)
        for (int p = 0; p < 4; ++p)
        {
            double sum = 0;
            for (int lag = 0; lag < 12; ++lag)
                sum += x[static_cast<size_t> (i - lag)] * taps[lag * 4 + p];
            top = std::max (top, std::abs (sum));
        }
    return top;
}

// The audit's case 15 and its neighbours: A at +0.89 (or a tone) joined to an App at +/-0.89.
inline bool switchJoins (bool toneA, float appLevel)
{
    using R = app_compare::RefOutput;
    constexpr R::Callback offline {true, true, false, false, false, 0};
    auto route = std::make_unique<R>();
    std::uint64_t now = 100, sequence = 1, first = 0, at = 0;
    if (! route->armQuiescent ({identity, 48000, 1, stereo, 100000000}, epoch)
        || ! state (*route, wire::State::audioValid, now)) return false;
    route->publishMatch (app_compare::planMatch ({-20, -12, 100, 100, epoch}, {-20, -12, 100, 100, epoch}, epoch));
    std::uint32_t bits {};
    std::memcpy (&bits, &appLevel, sizeof bits);
    std::array<float, frames> left {}, right {};
    float* pcm[] {left.data(), right.data()};
    std::vector<float> heard, alone;
    bool exact = true;
    const auto block = [&] (bool feed, R::Callback facts = {true, false, false, false, false, 0})
    {
        if (feed)
        {
            if (! pushSized (*route, sequence++, first, ++now, frames, bits, bits)) return false;
            first += frames;
        }
        else ++now;
        for (int i = 0; i < frames; ++i, ++at)
        {
            left[static_cast<size_t> (i)] = right[static_cast<size_t> (i)]
                = toneA ? static_cast<float> (0.89 * std::sin (0.1308 * static_cast<double> (at))) : 0.89f;
            alone.push_back (left[static_cast<size_t> (i)]);
        }
        const auto a = left;
        route->render (pcm, 2, frames, 48000, now, facts, [] {});
        exact = left == a && right == a;
        for (int i = 0; i < frames; ++i)
        {
            if (left[static_cast<size_t> (i)] != right[static_cast<size_t> (i)]) return false;
            heard.push_back (left[static_cast<size_t> (i)]);
        }
        return true;
    };
    const auto run = [&] (int blocks, bool feed) {
        for (int i = 0; i < blocks; ++i) if (! block (feed)) return false;
        return true;
    };
    // 64 blocks: the limiter has let go of the step into a DC App by then. A lasting App over the
    // ceiling is held at -1.10 dBTP less the 48 kHz boost reserve (0.8184).
    const float held = std::copysign (std::min (std::abs (appLevel * 0.999f), 0.8184f), appLevel);
    const auto playsApp = [&] { return std::abs (left[frames - 1] - held) < std::abs (held) * 0.02f; };
    if (! run (8, true) || ! exact) return false;                       // not selected: A
    route->select (true);
    if (! run (64, true) || ! playsApp()) return false;                 // A to App
    route->select (false);
    if (! block (true) || exact || ! run (8, true) || ! exact) return false;  // App to A, faded
    route->select (true);
    if (! run (64, true) || ! playsApp()) return false;
    // The App runs dry while it is chosen: it fades into silence, however long that takes, and comes back out of it.
    const auto silent = [&] { return std::all_of (left.begin(), left.end(), [] (float x) { return x == 0.f; }); };
    const auto noDaw = [&] { // on its way up from silence nothing exceeds what the App itself plays
        for (int i = 0; i < 64; ++i)
        {
            if (! block (true)) return false;
            for (float x : left) if (x * appLevel < 0 || std::abs (x) > std::abs (appLevel) * 1.001f) return false;
        }
        return true;
    };
    if (! block (false) || exact || silent() || ! run (8, false) || ! silent() || ! route->switching()) return false;
    if (! run (64, false) || ! silent() || ! noDaw() || ! playsApp()) return false;
    if (! block (false) || ! block (true) || ! noDaw() || ! playsApp()) return false; // a single lost block
    // A press for the DAW during that silence: the DAW comes up from it.
    if (! run (9, false) || ! silent()) return false;
    route->select (false);
    if (! block (false) || exact || ! run (8, false) || ! exact || route->switching()) return false;
    route->select (true);
    if (! block (false) || ! exact) return false; // chosen again, not heard since: the DAW until the App is there
    if (! run (64, true) || ! playsApp()) return false;
    // The same press while the App still fades into silence.
    if (! block (false)) return false;
    route->select (false);
    if (! block (false) || ! run (8, false) || ! exact) return false;
    route->select (true);
    if (! run (64, true) || ! playsApp()) return false;
    // The join peaks no higher than -1 dBTP, or than A alone where A is already higher.
    const double allowed = std::max (0.891251, meterPeak (alone));
    if (meterPeak (heard) > allowed * 1.001) { std::cerr << "join peak " << meterPeak (heard) << "\n"; return false; }
    // No click: a step is never larger than A's own plus 1/240 of the distance between the two.
    for (size_t i = 1; i < heard.size(); ++i)
        if (std::abs (heard[i] - heard[i - 1]) > (toneA ? 0.117f : 0.0f) + (0.89f + std::abs (appLevel)) / 200.f)
        { std::cerr << "step at " << i << " " << std::abs (heard[i] - heard[i - 1]) << "\n"; return false; }
    // Offline render gets A at once, bit for bit, and no crossfade is left over for later.
    if (! block (true, offline) || ! exact || route->switching()) return false;
    if (! run (64, true) || ! playsApp()) return false;
    // +18 dBFS is still sound; anything above it is a broken input: the comparison ends on A.
    float top = 8.0f, broken = 100.0f;
    std::uint32_t value {};
    std::memcpy (&value, &top, sizeof value);
    if (! pushSized (*route, sequence++, first, ++now, frames, value, value)) return false;
    first += frames;
    std::memcpy (&value, &broken, sizeof value);
    if (pushSized (*route, sequence++, first, ++now, frames, value, value) || route->armed()
        || ! route->switching()) return false;
    heard.clear();
    for (int i = 0; i < 8; ++i)
    {
        if (! block (false)) return false;
        for (int n = 0; n < frames; ++n)
            if (std::abs (left[static_cast<size_t> (n)]) > 0.8913f) return false;
    }
    return exact && ! route->switching();
}

inline bool switching()
{
    for (const bool tone : { false, true })
        for (const float level : { 0.89f, -0.89f, 0.25f })
            if (! switchJoins (tone, level)) { std::cerr << "switch tone " << tone << " app " << level << "\n"; return false; }
    return heardChoice::all();
}
}
