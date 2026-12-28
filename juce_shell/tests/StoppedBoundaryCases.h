#pragma once
// Opt-in native integration: actual endpoint callbacks and actual Rust receipts.
enum class BoundaryResume { postFirst, preFirst, both };
inline void boundaryRead (StalledEndpoints& p, BoundaryResume order)
{
    if (order == BoundaryResume::both) { p.tick(); return; }
    const bool postFirst = order == BoundaryResume::postFirst;
    const auto end = p.clock.nanos() + 250000000ULL;
    while (p.clock.nanos() < end)
    {
        if (postFirst) { p.post.observedHostAt (p.clock.nanos()); p.post.service (p.postId, &p.spec); }
        else { p.pre.observedHostAt (p.clock.nanos()); p.pre.service (p.preId, nullptr); }
        stoppedRealTime(); p.block (false);
        require (p.preOut == 0.f, "no successor sound while only one host has refreshed");
    }
    p.tick();
}
inline void verifyBoundaryCase (hypha::signal_product::EndpointIdentity id, const char* project,
                               int milliseconds, BoundaryResume order, bool pilot, bool signal)
{
    using namespace hypha::signal_product;
    std::cout << (signal ? "SIGNAL " : "AUTO ") << milliseconds << " ms, order " << static_cast<int> (order)
              << (pilot ? ", pilot" : "") << std::endl;
    StalledEndpoints pair (id, project, signal);
    pair.through = true;
    Word sequence = 0;
    std::uint32_t ordinal = 0;
    bool stalled = false, hadSound = false, finished = false;
    Word lastRun = 0;
    unsigned soundingRuns = 0;
    for (unsigned n = 0; n < 160000 && ! finished; ++n)
    {
        if (n % 5 == 0)
        {
            pair.tick();
            NativeResult result {};
            if (pair.post.takeResult (result))
            {
                if (! signal && result.session)
                {
                    require (result.ordinal > ordinal, "previous AUTO points retained in order");
                    ordinal = result.ordinal;
                    finished = result.finished != 0;
                }
                else if (signal && result.count == 3) finished = true;
            }
            if (! finished && pair.pressOnceReady (sequence + 1)) ++sequence;
        }
        if (finished) break;
        stoppedRealTime(); pair.block();
        // SIGNAL at -18 dBFS has four pilots. The body reuses the last ordinal,
        // so count distinct runs that actually produced sound, not blocks or clicks.
        if (signal && ! stalled && pair.preOut > 0.f)
        {
            EndpointLease lease {};
            require (kirin_hypha_product_signal_v1()->acquireTrial (pair.post.fileSerial(), &lease) && lease.run,
                     "each sounding run must belong to the current POST");
            if (lease.run != lastRun)
            {
                lastRun = lease.run;
                ++soundingRuns;
            }
        }
        const bool eligible = pilot ? sequence == 1 : signal ? soundingRuns > 4 : ordinal >= 2;
        if (! stalled && eligible && hadSound && pair.preOut == 0.f)
        {
            // No inspection, host stamp, service or UI press during the stall.
            const auto end = pair.clock.nanos() + Word (milliseconds) * 1000000ULL;
            while (pair.clock.nanos() < end) { stoppedRealTime(); pair.block (false); }
            boundaryRead (pair, order);
            stalled = true;
        }
        hadSound = pair.preOut != 0.f;
    }
    if (! stalled || ! finished)
        std::cout << "stalled " << stalled << ", finished " << finished << ", ordinal " << ordinal << ", sounding runs " << soundingRuns
                  << ", PRE " << pair.preOut << ", muted " << pair.post.ownsPostOutput() << ", revoked " << pair.wasRevoked << std::endl;
    require (sequence == 2, "a stall must not replay a press or skip the question");
    require (stalled && finished && (signal || ordinal >= 2), "boundary stall preserves and completes real measurement");
}
inline void verifyStoppedBoundaryCases()
{
    using namespace hypha::signal_product;
    EndpointIdentity id {};
    id.host.prepare = id.host.clockEpoch = 1; id.host.rate = 48000;
    id.host.channels = 2; id.host.precision = 32;
    put (id.build, HYPHA_SOURCE_COMMIT ":" HYPHA_SOURCE_STATE ":" JucePlugin_VersionString);
   #if JUCE_WINDOWS
    id.process = static_cast<std::uint32_t> (_getpid());
   #else
    id.process = static_cast<std::uint32_t> (getpid());
   #endif
    const StoppedTestHost describedDaw;
    const auto base = describedStopped (id, "Logic Pro", "AUHostVersion 0x000c0400", 1);
    for (bool pilot : {false,true})
        for (int ms : {2500,9000})
            for (auto order : {BoundaryResume::postFirst,BoundaryResume::preFirst,BoundaryResume::both})
                verifyBoundaryCase (base, "ef1c2a4e-aaaa-4c8e-9d2b-0a1b2c3d4e5f", ms, order, pilot, false);
    for (int ms : {2500,9000})
        for (auto order : {BoundaryResume::postFirst,BoundaryResume::preFirst,BoundaryResume::both})
            verifyBoundaryCase (base, "ef1c2a4e-bbbb-4c8e-9d2b-0a1b2c3d4e5f", ms, order, false, true);
    StalledEndpoints expired (base, "ef1c2a4e-cccc-4c8e-9d2b-0a1b2c3d4e5f");
    expired.playUntilPressable(); require (expired.wasReady, "expired rig ready");
    wait_cause::endpointLatch.take();
    const auto end = expired.clock.nanos() + 10100000000ULL;
    while (expired.clock.nanos() < end) expired.block (false);
    require (wait_cause::endpointLatch.take().cause == wait_cause::Cause::evidenceStale, "ten seconds identifies actual stale evidence");
}
