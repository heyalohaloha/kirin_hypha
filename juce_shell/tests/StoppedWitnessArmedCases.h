#pragma once
// Included by StoppedMeasurementScope.h. In a block the PRE runs before the registry's next
// poll. The PRE itself refuses the first sound of a take when a required observer of that
// press has stopped answering (100 ms) or has heard sound in the meantime.
void verifyArmedWitnessGate (const hypha::signal_product::EndpointIdentity& id)
{
    using namespace hypha::signal_product;
    using O = WitnessObservation;
    const auto host = describedStopped (id, "Logic Pro", "AUHostVersion 0x000c0400", 1);
    const char* project = "5d1c2a4e-7777-4c8e-9d2b-0a1b2c3d4e5f";
    // The block after the press that carries the first sound, with the watcher answering. A real thread
    // reads the receipts, so a busy machine can sound a block earlier the next time: see below.
    int first = -1;
    enum Watcher { answers, stops, hears, hearsLater, hearsUnplaced };
    for (const auto watcher : { answers, stops, hears, hearsLater, hearsUnplaced })
    for (bool met = false; ! met;)
    {
        met = true;
        StoppedRig rig (host, project, true);
        const auto watching = rig.extra[0].serial;
        // Block n counts from the press. Stopping: unheard for 5 blocks of 21 ms, so 85 ms at the
        // poll before the first sound (accepted) and over 100 ms at the block that would carry it.
        const auto watch = [&] (int n) { rig.extra[0].serial = watcher == stops && n >= first - 4 ? 0 : watching; };
        for (int n = -110; n < 0; ++n) { if (n == -12) rig.untilReady(); watch (n); rig.quiet (1); }
        require (rig.state.ready && ! rig.wrote, "ready, and the PRE is silent before the press");
        require (rig.api->control (&rig.ports[1], press, rig.state.generation, 1, &rig.state), "press");
        int n = 0;
        for (; n < 600 && ! rig.wrote && ! rig.state.revoked; ++n)
        {
            watch (n);
            stoppedRealTime();
            rig.block (watcher == hears && n == first ? O::heard : O::quiet, O::quiet);
        }
        rig.extra[0].serial = watching;
        // Sounded before the block this case is about, while the watcher still counted: try again around that block.
        if ((watcher == stops || watcher == hears) && rig.wrote && ! rig.state.revoked && n - 1 < first)
        {
            first = n - 1; met = false;
            continue;
        }
        if (watcher == answers)
        {
            require (rig.wrote && ! rig.state.revoked, "control: with its watcher answering the PRE sounds");
            first = n - 1;
            std::cout << "armed watcher: the first sound is in block " << first << " after the press" << std::endl;
            continue;
        }
        if (watcher == hearsLater || watcher == hearsUnplaced) // the sound reached the watcher after the first block of the take
        {
            require (rig.wrote && ! rig.state.revoked, "the take sounds until its watcher hears it");
            stoppedRealTime();
            rig.unplaced = watcher == hearsUnplaced; // heard is heard, also where the DAW gave no position
            rig.block (O::heard, O::quiet);
            rig.unplaced = false;
        }
        require (! rig.wrote && rig.state.revoked, "a lapsed watcher: the PRE writes nothing before any poll");
        require (rig.state.witnessTrip == (watcher == stops ? O::invalid : O::heard), "the refusal names its reason");
        for (int i = 0; i < 40; ++i) // a watcher that answers again does not bring the old press back
        {
            stoppedRealTime();
            rig.block (O::quiet, O::quiet);
            require (! rig.wrote, "a lapsed permission is not revived");
        }
    }
}
