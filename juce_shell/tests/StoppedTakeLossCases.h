#pragma once
// A stopped take on a host under load: a callback that comes late keeps the take;
// a take that can no longer be read ends at once, not at the 23 s output limit.
// Included by StoppedMeasurementScope.h after StoppedWitnessLateCases.h.

// The reader of the block receipts is an ordinary thread. One second without it, at
// the smallest usual buffer, must not lose a receipt; a real gap still ends the take.
inline void verifyReceiptsWhileTheReaderIsHeldBack()
{
    using namespace hypha::signal_measure::native_receipts;
    using Word = std::uint64_t;
    const Binding binding { 1, 2, 3, 4, 5, 2 };
    const auto receipt = [] (int block) {
        Receipt r;
        r.plan = 1; r.preparation = 2; r.pair = 3; r.run = 4; r.clock = 5; r.epoch = 2;
        r.tickNanos = Word (block + 1) * 1333333; r.position = std::int64_t (block) * 64;
        r.frames = r.written = 64;
        return r;
    };
    auto held = std::make_unique<Exchange> (7u, binding);
    require (held->claim (Producer::pre, 11, 7, binding) && held->claim (Producer::post, 12, 7, binding), "claim");
    constexpr int second = 48000 / 64;
    for (int i = 0; i < second; ++i)
        require (held->publish (Producer::pre, 11, receipt (i)), "a second of blocks waits for the reader");
    Cursor cursor;
    Receipt out;
    for (int i = 0; i < second; ++i)
        require (cursor.next (*held, Producer::post, 12, out) == Cursor::Read::observation
                 && out.position == std::int64_t (i) * 64, "and every block is read in order");
    require (held->publish (Producer::pre, 11, receipt (second + 1)), "publish past a missing block");
    require (cursor.next (*held, Producer::post, 12, out) == Cursor::Read::discontinuity, "a missing block still ends it");
}

// A plug-in that hums or hisses never falls below -100 dBFS. Its own steady noise,
// measured before the first test sound, is what "quiet again" means behind it.
inline void verifyNoisyChain (const hypha::signal_product::EndpointIdentity& host)
{
    using namespace hypha::signal_product;
    const auto run = [&] (float hiss, const char* project, int blocks)
    {
        (void) wait_cause::registryLatch.take();
        auto rig = std::make_unique<StoppedRig> (host, project);
        rig->through = true;
        rig->hiss = hiss;
        rig->pressAndSound();
        rig->mayReturn = true;
        for (int i = 0; i < blocks && ! rig->state.revoked && ! rig->returned; ++i)
        {
            rig->realBlock();
        }
        return rig;
    };
    auto steady = run (1.0e-3f, "2c1d2e3f-cccc-4c8e-9d2b-0a1b2c3d4e5f", 600);
    if (! steady->returned)
        std::printf ("noisy chain: %s\n", wait_cause::word (wait_cause::registryLatch.take().cause));
    require (steady->returned, "POST comes back behind a chain that hisses at -60 dBFS");
    steady.reset(); // one synthetic host at a time
    const auto loud = run (3.0e-2f, "3c1d2e3f-dddd-4c8e-9d2b-0a1b2c3d4e5f", 1400);
    require (loud->state.revoked, "a chain that never falls quiet ends the take");
    const auto why = wait_cause::registryLatch.take();
    if (why.cause != wait_cause::Cause::chainSounds) std::printf ("loud chain: %s\n", wait_cause::word (why.cause));
    require (why.cause == wait_cause::Cause::chainSounds, "and says that the chain still sounds");
}

inline void verifyLateCallbackAndLostTake (hypha::signal_product::EndpointIdentity id)
{
    using namespace hypha::signal_product;
    verifyReceiptsWhileTheReaderIsHeldBack();
    const auto host = describedStopped (id, "Logic Pro", "AUHostVersion 0x000c0400", 1);
    {
        StoppedRig rig (host, "0c1d2e3f-aaaa-4c8e-9d2b-0a1b2c3d4e5f");
        rig.pressAndSound();
        for (const int late : { 25, 40, 60 }) // on top of the 21 ms block, below the 100 ms gap
        {
            rig.clock.advance (std::chrono::milliseconds (late));
            rig.quiet (1);
            require (rig.wrote && ! rig.state.revoked, "a late callback does not end the take");
        }
    }
    verifyNoisyChain (host);
    (void) wait_cause::registryLatch.take(); // what the cases above left
    StoppedRig rig (host, "1c1d2e3f-bbbb-4c8e-9d2b-0a1b2c3d4e5f");
    rig.pressAndSound();
    rig.through = true;
    rig.preInput = 0.1f; // sound reaches PRE: it withholds its signal for good
    rig.quiet (1);
    require (! rig.wrote, "PRE is silent from the block that carries other sound");
    rig.preInput = 0.0f;
    int blocks = 0;
    for (; blocks < 100 && ! rig.state.revoked; ++blocks)
    {
        rig.realBlock();
        require (! rig.wrote && rig.postPeak == 0.0f, "nothing leaves PRE or POST meanwhile");
    }
    require (rig.state.revoked, "a take PRE gave up on is withdrawn within about two seconds");
    const auto why = wait_cause::registryLatch.take();
    if (why.cause != wait_cause::Cause::preWithheld) std::printf ("lost take: %s\n", wait_cause::word (why.cause));
    require (why.cause == wait_cause::Cause::preWithheld, "and says that PRE withheld its signal");
}
