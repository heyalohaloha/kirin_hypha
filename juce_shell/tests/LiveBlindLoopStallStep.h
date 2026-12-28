#pragma once

void checkLoopStallCompletedBlocks() const
{
    requireWithState (hypha::tests::loopStallProgress (audioBlocks.load(), loopStallBlockBudget (blockFrames))
        == hypha::tests::LoopStallProgress::wait, "Loop-stall condition not reached within the completed callback budget");
}

static constexpr auto loopStallBlockBudget = hypha::tests::loopStallBlockBudget;

// Included in BlindContract. Two 1.1 s stalls during a LOOP that was entered from linear playback
// with a fixed MATCH. First the callbacks only arrive late: the host's continuous clock still names
// the next sample, so the proven PRE stays. Then the host skips that audio (clock and position move
// on): POST plays at once and the cause is given. PRE returns only once its own reports name the same
// occurrence again, and then every sample is the exact delayed input. Every step is counted in loop
// laps, never in the test machine's time.
void loopStallStep()
{
    using Reason = hypha::live_compare::RecoveryReason;
    const auto status = post->liveCompareStatus();
    switch (loopStallStage)
    {
        case 0: // arm the late callback once the named LOOP plays PRE with the fixed MATCH
            if (! status.matchReady || ! status.preAudible || clock.loop.laps.load() < 20) return;
            loopStallLap = clock.loop.laps.load() + 2;
            stallAtLap.store (loopStallLap);
            loopStallStage = 1;
            return;
        case 1: // ten laps after the late callback: the same PRE, exact; then arm the lost audio
            if (stallAtLap.load() >= 0 || clock.loop.laps.load() < loopStallLap + 10) return;
            requireWithState (status.active && status.preAudible && status.matched
                                  && status.observation != Reason::loopClockUnavailable && loopPcmErrors.load() == 0,
                              "a late callback with a continuous host clock keeps the proven PRE");
            loopStallLap = clock.loop.laps.load() + 2;
            loopPcmAuditActive.store (false); // the lost audio itself is judged by the blocks after it
            stallLosesAudio.store (true);
            stallAtLap.store (loopStallLap);
            loopStallStage = 2;
            return;
        case 2: // the product reports the occurrence it cannot identify, within twenty laps
            if (stallBlock.load() < 0 || status.observation != Reason::loopClockUnavailable)
            {
                requireWithState (clock.loop.laps.load() < loopStallLap + 20,
                                  "audio the host skipped is reported within twenty laps");
                return;
            }
            require (status.active && ! status.preAudible && ! status.matched && status.preSelected,
                     "after the stall POST plays, the MATCH is not current, and the same selection awaits genuinely new proof");
            loopStallLap = clock.loop.laps.load();
            loopStallStage = 3;
            return;
        case 3: // ten more laps: whichever side plays, every steady block is exact
            if (clock.loop.laps.load() < loopStallLap + 10) return;
            std::cout << "loop stall: POST frames " << stallPostFrames.load() << " errors " << stallPostErrors.load()
                      << ", PRE frames " << stallPreFrames.load() << " errors " << stallPreErrors.load()
                      << ", PRE audible " << status.preAudible << ", matched " << status.matched << std::endl;
            require (stallPreErrors.load() == 0 && stallPostErrors.load() == 0,
                     "after the stall every steady block is the exact side the screen names");
            require (stallPreFrames.load() + stallPostFrames.load() >= 9 * LiveBlindLoopFixture::length,
                     "the steady blocks after the stall were measured");
            require (loopPcmErrors.load() == 0, "before the stall, the named LOOP was exact");
            clock.loop.requested.store (false);
            loopStallStage = 4;
            return;
        case 4:
            if (! status.preAudible) return;
            require (status.active && status.preSelected, "linear playback restores the same PRE after loop off");
            require (click ("observatory-live-end"), "END stays available");
            loopStallStage = 5;
            return;
        default: // END returns the normal output
        {
            post->serviceLiveCompare(); // consume the RT receipt before reading the result
            const auto ended = post->liveCompareStatus();
            if (ended.active || ended.finishing) return;
            require (ended.postActual == 1.0f, "END returns to exact unity POST");
            std::cout << "Live Blind product: PASS loop stall gives the cause, plays only exact audio, ends\n";
            passed = true;
            stopTimer();
            juce::MessageManager::getInstance()->stopDispatchLoop();
            return;
        }
    }
}

int loopStallStage = 0;
std::atomic<bool> stallLosesAudio { false };
std::int64_t loopStallLap = 0;
