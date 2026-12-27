#pragma once
#include "../../src/live_compare/ReaperPdcMailbox.h"
#include "ReaperFixture.h"

namespace w5_linear_pdc_test
{
using namespace reaper_fixture;
struct Role
{
    ReaperPdcMailbox mailbox;
    std::uint64_t now = 1'000'000'000, count = 0;
    BlockClock current;

    void callback (std::uint64_t step = 5'333'333)
    {
        current = {};
        current.clock = current.project = static_cast<std::int64_t> (count++) * frames;
        current.frames = frames;
        current.playing = current.clockValid = current.projectValid = true;
        current.clockBasis = static_cast<std::uint8_t> (ClockBasis::reaperProcessing);
        current.clockAuthority = static_cast<std::uint8_t> (ClockAuthority::certifiedProject);
        current.wallNanos = now += step;
        mailbox.observe (current, rate, true);
    }

    void read (const ReaperPdcObservation& exact, bool twiceEqual = true, std::uint64_t delayNs = 0)
    {
        ReaperCallbackWitness witness;
        require (mailbox.witness (witness), "each test PDC read is bracketed by this role's callback");
        mailbox.publish (exact, witness, witness, true, now + delayNs, twiceEqual);
    }

    void settle (const ReaperPdcObservation& exact)
    { read (exact); callback(); read (exact); callback(); }
};

inline void w5_reaper_linear_pdc_generation()
{
    const ReaperPdcObservation chain { 13, 17, 480, true, 19, 23, 480, 41, 43 };
    Role pre, post;
    pre.callback(); post.callback();
    pre.read (chain); pre.callback();
    require (!pre.current.w5Pdc.valid(), "one exact observation is not a W5 credential");
    pre.read (chain); pre.callback(); post.settle (chain);
    require ((W5PdcPair { pre.current.w5Pdc, post.current.w5Pdc }).valid(), "two exact independent role reads pair");
    const auto initial = post.current.w5Pdc;
    require (post.mailbox.currentW5Control (post.now) == initial.control, "accepted callback shares current control token");
    post.read (chain, false);
    require (!post.mailbox.currentW5Control (post.now), "two disagreeing timer reads retire W5 before a new callback");
    post.callback();
    require (!post.current.w5Pdc.valid() && post.current.runtimeChainA != 0,
             "disagreement between the two raw reads revokes only W5");
    post.read (chain); post.callback();
    require (!post.current.w5Pdc.valid(), "no recovery after just one new exact read");
    post.read (chain); post.callback();
    require ((W5PdcPair { pre.current.w5Pdc, post.current.w5Pdc }).valid()
        && initial.generation != post.current.w5Pdc.generation
        && pre.current.w5Pdc.generation != post.current.w5Pdc.generation,
        "same chain pairs despite independent role-local revision numbers");
    auto lower = chain; lower.delay = lower.reported = 240; lower.chainA ^= 2;
    post.read (lower);
    require (!post.mailbox.currentW5Control (post.now), "refill revokes the old control token immediately");
    post.callback();
    require (!post.current.w5Pdc.valid() && post.current.maximumDelaySamples == 480,
             "refill keeps old LISTEN bound, but no W5 authority");
    post.settle (chain);
    require (post.current.w5Pdc.valid(), "fresh chain observed after refill");
    const auto beforeRace = post.current.w5Pdc;
    post.read (chain, true, 2'000'000); post.callback (1'000'000);
    require (!post.current.w5Pdc.valid(), "certificate read newer than the callback cannot be retained for W5");
    post.settle (chain);
    require (post.current.w5Pdc.valid() && !beforeRace.sameRole (post.current.w5Pdc), "race breaks the W5 generation");
    post.callback (501'000'000);
    require (!post.current.w5Pdc.valid() && post.current.runtimeExpired, "ordinary expiry never borrows the old certificate");
    post.read (chain); post.callback();
    require (!post.current.w5Pdc.valid(), "expired raw observations cannot count toward fresh pairing");
    post.read (chain); post.callback();
    require (post.current.w5Pdc.valid(), "two new exact observations recover after expiry");
    post.mailbox.invalidate(); post.callback();
    require (!post.current.w5Pdc.valid(), "host reset fences this role immediately");
}
}
