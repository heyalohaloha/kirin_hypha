#pragma once
#include "AppCompareRefFixture.h"
#include "../src/app_compare/PostAppMatch.h"
#include "../src/app_compare/PostHelperRefCommands.h"

namespace hypha::tests::app_ref
{
inline bool firstMatchNormalCallbackLane(int rate, int block, bool throughWorker)
{
    using namespace hypha::app_compare;
    RefOutput route;
    if (! route.armQuiescent ({identity, static_cast<std::uint32_t>(rate), 1, stereo, 100000000}, epoch, true))
        return false;
    route.chooseApp (true); // initial compare intent is not the render selection
    int filled = 0;
    std::uint64_t sequence = 1;
    constexpr auto callback = RefOutput::Callback {true, false, false, false, false, 0};
    const auto run = [&](float input, bool tone = false, bool expectApp = false)
    {
        std::array<float, 2048> a {}, b {};
        a.fill(input);
        b.fill(-input);
        if (tone)
            for (int i = 0; i < block; ++i)
            {
                a[i] = input * std::sin (6.283185307179586f * ((filled + i) % 48) / 48.f);
                b[i] = -a[i];
            }
        auto aBefore = a, bBefore = b;
        float* pcm[] {a.data(), b.data()};
        const std::uint64_t now = 1000000000u + static_cast<std::uint64_t>(filled) * 1000000000u / rate;
        for (int offset = 0; offset < block;)
        {
            const auto frames = std::min (app_ref::frames * 2, block - offset);
            if (! pushSized (route, sequence, filled + offset, now, frames,
                             0, 0, false, sequence == 1, true, rate)) return false;
            ++sequence; offset += frames;
        }
        filled += block;
        std::uint64_t outEpoch = 999;
        const bool rendered = route.render (pcm, 2, block, rate, now, callback, [] {}, &outEpoch);
        if (! expectApp) return ! rendered && ! outEpoch && a == aBefore && b == bBefore;
        return rendered && outEpoch == epoch && a != aBefore && b != bBefore;
    };
    // Accepted ordinary PCM arrives on every callback. Deliberately no
    // measurement consumer until production has made its initial selection.
    for (unsigned i = 0; i < PostAppMatchQueue::capacity + 4; ++i)
        if (! run (0.25f)) return false;
    auto* queue = route.matchInput (epoch);
    if (! queue) return false;
    if (queue->overflow()) return false;
    unsigned oldPairs = 0;
    queue->consume ([&](const auto&) { ++oldPairs; });
    if (oldPairs != 0 || route.matchPercent() != 0) return false;

    if (throughWorker)
    {
        PostHelperRefCommands owner;
        using Phase = PostHelperLifecycle::Phase;
        const auto verified = PostHelperBundleAdmission::verified;
        const PostHelperRefCommands::SourceEvidence source {42, 1, 0, true, true};
        owner.request (PostAppAction::choose, epoch, verified);
        owner.observe (epoch, PostHelperLifecycle::Event::helloVerified);
        owner.observeChoice (epoch, source);
        owner.request (PostAppAction::start, epoch, verified);
        if (owner.observeCaptureReady (epoch, source, PostHelperRefCommands::CaptureAdmission::userPermitted,
                                       route.productFrameAccepted (epoch)).effect.phase != Phase::armed) return false;
        route.select (true);
        PostAppMatch worker (epoch, {});
        // The last callback straddles tick 100. The entire callback remains A.
        for (int received = 0; received < 10 * rate; received += block)
        {
            if (! run (0.125f, true)) return false;
            const auto done = std::min (100, (received + block) * 10 / rate);
            const auto expected = done == 100 ? PostAppMatch::Result::matched : PostAppMatch::Result::pending;
            if (worker.service (route, {}) != expected || route.matchPercent() != done
                || route.observedOutputEpoch() || queue->overflow()) return false;
        }
        const auto match = route.initialMatchDisplay (epoch);
        if (! match.known || match.acceptedTicksPerSource != 100
            || std::abs (match.baseGainDb - 20 * std::log10 (0.125 / 0.08)) > 0.02) return false;
        // 5 ms of delay line, then 5 ms of crossfade from A, before the App is all that plays.
        for (int warmed = 0; warmed < rate / 100; warmed += block) (void) run (0.125f, true, true);
        if (! run (0.125f, true, true) || route.observedOutputEpoch() != epoch) return false;
        owner.observeAudioOutput (route.observedOutputEpoch(), true);
        return owner.listening();
    }

    // Same stream once selected: fresh pairs, no audible write while matching,
    // queued samples arrive as produced; stale pre-selection PCM is not used.
    route.select (true);
    int accepted = 0;
    bool pairsCorrect = true;
    for (int i = 0; i < 20; ++i)
    {
        if (! run (0.125f)) return false;
        queue->consume ([&](const auto& p)
        {
            pairsCorrect &= p.frames == block && p.channels == 2 && p.rate == rate
                && p.a[0] == 0.125f && p.a[1] == -0.125f;
            accepted += p.frames;
        });
    }
    if (! pairsCorrect || accepted != 20 * block || queue->overflow() || route.observedOutputEpoch()) return false;
    return true;
}

inline bool firstWindowsMatchWaitsForSelection()
{
    for (int rate : {44100, 48000, 96000})
        for (int block : {64, 128, 256, 512, 1024, 2048})
            if (! firstMatchNormalCallbackLane (rate, block, false)
                || ! firstMatchNormalCallbackLane (rate, block, true)) return false;
    return true;
}
}
