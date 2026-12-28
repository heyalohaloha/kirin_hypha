#pragma once

    // What a failure on a slow test machine needs to explain itself: where the round trip stood,
    // the session's state and reasons, and the longest stall of the fixture's own audio thread.
    void requireWithState (bool ok, const char* message) const
    {
        if (ok) return;
        const auto compare = post->liveCompareStatus();
        const auto blind = post->liveBlindStatus();
        std::cerr << "Live Blind product state: stage " << stage << ", blind stage " << static_cast<int> (blind.stage)
                  << ", blind reason " << static_cast<int> (blind.reason) << "/" << static_cast<int> (blind.observation)
                  << ", active " << compare.active << ", matched " << compare.matched << ", finishing " << compare.finishing
                  << ", gain " << compare.gain << ", reason " << static_cast<int> (compare.reason) << "/"
                  << static_cast<int> (compare.observation) << ", laps " << clock.loop.laps.load()
                  << ", longest callback interval " << longestCallbackMicros.load() / 1000.0 << " ms";
        if (loopStall) std::cerr << ", loop phase=" << loopStallStage << ", completed blocks=" << audioBlocks.load()
                                 << ", injected at block=" << stallBlock.load();
        std::cerr << '\n';
        require (false, message);
    }
