#pragma once
#include <chrono>
// Included inside the test namespace; the .cpp includes the product headers at global scope.
// What the slow-stage case does not reach: a press beside the reader, a new offer while a
// stopped stage is still computing, a stage that throws, and a project closed mid-stage.
inline void verifyN1870StageEnds (hypha::signal_product::EndpointIdentity id)
{
    using namespace hypha::signal_product;
    using namespace std::chrono;
    using Action = hypha::signal_measure::NativeCallback::UserAction;
    const auto described = describedStopped (id, "Logic Pro", "AUHostVersion 0x000c0400", 1);
    registryLongestForTestUs.store (0);
    stageThreadForTest.store (0);
    stageUnderRegistryForTest.store (false);
    const auto enter = [] (StalledEndpoints& pair) {
        stageDelayEnteredForTest.store (false);
        require (pair.press (1), "N1870 press for a stage");
        for (int i = 0; i < 1200 && ! stageDelayEnteredForTest.load(); ++i) { stoppedRealTime(); pair.play (1); }
        require (stageDelayEnteredForTest.load(), "N1870 the reader is inside the stage");
    };
    // A reader let out of a held stage goes on by itself. Until it is gone it could take the next case's marks,
    // the throw above all, for a measurement nobody watches any more.
    const auto heldReaderLeaves = [] (const char* told) {
        require (stageHeldReaderForTest.left (seconds (5)), told);
        stageHeldReaderForTest.watch();
    };
    stageHeldReaderForTest.watch();
    {
        StalledEndpoints pair (described, "81000123-aaaa-4c8e-9d2b-0a1b2c3d4e5f");
        pair.through = true;
        pair.playUntilPressable();
        require (pair.wasReady, "N1870 offer ready before the reader hold");
        readerHoldEnteredForTest.store (false);
        readerHoldForTestMs.store (30);
        while (! readerHoldEnteredForTest.load()) std::this_thread::yield();
        require (pair.press (1), "N1870 a press beside the reader's short work is not refused");
    }
    {
        StalledEndpoints pair (described, "82000123-aaaa-4c8e-9d2b-0a1b2c3d4e5f");
        pair.through = true;
        pair.playUntilPressable();
        const auto first = pair.post.currentActionGeneration();
        stageHoldForTest.store (true);
        enter (pair);
        require (stageThreadForTest.load() != std::hash<std::thread::id>{} (std::this_thread::get_id())
                 && ! stageUnderRegistryForTest.load(),
                 "N1870 the stage runs off the screen thread and outside the registry lock");
        require (! pair.press (2), "N1870 a press while the stage is held starts nothing");
        require (pair.post.userAction (Action::stop, 0), "N1870 Stop while the stage is held");
        for (int i = 0; i < 300 && (pair.post.currentActionGeneration() == first
                                   || pair.post.currentActionGeneration() == 0); ++i)
        { stoppedRealTime(); pair.play (1); }
        require (pair.post.currentActionGeneration() != 0 && pair.post.currentActionGeneration() != first,
                 "N1870 a new offer does not wait for a stopped calculation");
        require (wait_cause::endBook.find (first) == wait_cause::Cause::userStop, "N1870 the first reason stays");
        stageHoldForTest.store (false);
        pair.play (20);
    }
    heldReaderLeaves ("N1870 the reader of the stopped stage is gone before the next case");
    {
        StalledEndpoints pair (described, "83000123-aaaa-4c8e-9d2b-0a1b2c3d4e5f");
        pair.through = true;
        pair.playUntilPressable();
        const auto first = pair.post.currentActionGeneration();
        stageThrowForTest.store (true);
        require (pair.press (1), "N1870 press before a throwing stage");
        for (int i = 0; i < 1200 && wait_cause::endBook.find (first) == wait_cause::Cause::none; ++i)
        { stoppedRealTime(); pair.play (1); }
        // Printed so that a failure names the reason that came first. Only what is read here anyway: asking the
        // endpoint for its generation could itself end an offer.
        const auto cause = wait_cause::endBook.find (first);
        std::printf ("N1870_THROW\treached=%d\tcause=%s\trevoked=%d\n", stageThrowForTest.load() ? 0 : 1, wait_cause::word (cause),
                     pair.wasRevoked ? 1 : 0);
        require (! stageThrowForTest.load() && cause == wait_cause::Cause::nextStage,
                 "N1870 a stage that throws ends the measurement with a reason");
    }
    for (const bool post : { false, true })
    {
        {
            StalledEndpoints pair (described, post ? "85000123-aaaa-4c8e-9d2b-0a1b2c3d4e5f"
                                                   : "86000123-aaaa-4c8e-9d2b-0a1b2c3d4e5f");
            pair.through = true;
            pair.playUntilPressable();
            const auto first = pair.post.currentActionGeneration();
            stageHoldForTest.store (true);
            enter (pair);
            // One side is prepared again by its DAW: its old port leaves the registry.
            ++(post ? pair.postId : pair.preId).host.prepare;
            const auto until = steady_clock::now() + milliseconds (10000); // the stage stays held over this tick
            pair.tick();
            require (steady_clock::now() < until && wait_cause::endBook.find (first) != wait_cause::Cause::none,
                     "N1870 a port that leaves ends the held stage without waiting for it");
            stageHoldForTest.store (false);
            for (int i = 0; i < 20; ++i) { std::this_thread::sleep_for (milliseconds (1)); pair.tick(); }
        }
        heldReaderLeaves ("N1870 the reader of the stage whose port left is gone before the next case");
    }
    {
        StalledEndpoints pair (described, "87000123-aaaa-4c8e-9d2b-0a1b2c3d4e5f");
        pair.through = true;
        pair.playUntilPressable();
        const auto first = pair.post.currentActionGeneration();
        stageReclaimedForTest.store (false);
        stageReclaimAfterReadyForTest.store (true);
        require (pair.press (1), "N1870 press for a result taken back");
        for (int i = 0; i < 1200 && ! stageReclaimedForTest.load(); ++i) { stoppedRealTime(); pair.play (1); }
        require (stageReclaimedForTest.load(), "N1870 the reader took the ready result back");
        for (int i = 0; i < 20; ++i) { std::this_thread::sleep_for (milliseconds (1)); pair.tick(); }
        require (wait_cause::endBook.find (first) == wait_cause::Cause::none,
                 "N1870 a result taken back between the check and the peek does not end the measurement");
    }
    {
        stageHeldReaderForTest.watch();
        {
            StalledEndpoints pair (described, "84000123-aaaa-4c8e-9d2b-0a1b2c3d4e5f");
            pair.through = true;
            pair.playUntilPressable();
            stageHoldForTest.store (true);
            enter (pair);
        } // both ports leave, as when a project closes
        stageHoldForTest.store (false);
        require (stageHeldReaderForTest.left (milliseconds (500)),
                 "N1870 after a project closes the reader ends without another registry call");
        kirin_hypha_product_signal_v1()->collectRetired();
    }
    // Printed, not judged: the stages above run while this thread keeps answering.
    std::printf ("N1870_SCREEN_MAX_MS\t%.3f\n", registryLongestForTestUs.load() / 1000.0);
}
