#pragma once
// Included inside ProductPair. Only receiptReader holds exclusive non-RT ownership here.
    std::unique_ptr<ProductPair> nextStage (Word run, Word take, std::uint32_t slot)
    {
        if (! run || ! take || ! retiring.load() || ! live() || ! lifetime->reclaimed.load()
            || postGone || preGone || ! pressSequence || sides[1].ownsPostOutput()) return {};
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
        stageThreadForTest.store (std::hash<std::thread::id>{} (std::this_thread::get_id()));
        if (inRegistryCallForTest) stageUnderRegistryForTest.store (true);
        if (const auto delay = stageDelayForTestMs.exchange (0))
        {
            testDelayedStage=true;
            stageDelayFinishedForTest.store (false);
            stageDelayEnteredForTest.store (true);
            for(unsigned ms=0; ms<delay && !stage.isCancelled(); ms+=5)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            if(stage.isCancelled()){stageDelayFinishedForTest.store(true);return {};}
            stageDelayFinishedForTest.store (true);
        }
        if (stageHoldForTest.load())
        {
            testHeldStage = true;
            stageDelayEnteredForTest.store (true);
            while (stageHoldForTest.load()) std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }
        if (stageThrowForTest.exchange (false)) throw std::bad_alloc();
#endif
        settleLate();
        std::int64_t first {}, last {};
        if (! kirin_hypha_product_window (lifetime->owner.get(), &first, &last)
            || first < 0 || last <= first)
        {
            const auto lost = kirin_hypha_product_withdrawn (lifetime->owner.get());
            wait_cause::registryLatch.note (lost == 1 ? WaitCause::preWithheld
                : lost == 2 ? WaitCause::captureLost : WaitCause::nextStage, widestCallbackMs());
            if (lost == 1 || lost == 2) noteEnd (lost == 1 ? WaitCause::preWithheld : WaitCause::captureLost);
            return {};
        }
        const auto observation = bank.observation (witnesses, static_cast<Word> (first),
            static_cast<Word> (last), live_compare::callbackWallNanos());
        if (continuityBoundary && ! continuous (continuityBoundary)) { revoke (WaitCause::continuity); return {}; }
       #if JUCE_MAC || JUCE_WINDOWS
        // This is an observation of a real existing owner, not a new owner
        // or an invitation to press. The Rust return is bound to the exact
        // initial AUTO/capture. A third-party master is checked separately.
        const auto& h = prepared.pair.post.host;
        if (observation == WitnessObservation::quiet && witnesses.master && ! witnesses.relative
            && (studioDeviceBufferNotice (h.wrapper,h.executable) || cubaseVst3DeviceBufferNotice (h.wrapper,h.executable)
               #if JUCE_WINDOWS
                || sonarDeviceBufferNotice (h.wrapper,h.executable)
               #endif
                )
            && kirin_hypha_product_first_pilot_return_seen (lifetime->owner.get(),
                                                           prepared.pair.run,prepared.pair.take,pressSequence))
            admission_diag::observeStoppedContentPlan ("existing_first_pilot_return_and_independent_quiet_observed");
       #endif
        if (observation == requiredObservation() && prepared.pair.pre.route == 1
            && prepared.pair.pre.topology && prepared.pair.pre.topology == prepared.pair.post.topology)
            lastVerifiedBoundary = static_cast<Word> (last);
        // Never affect whether a measurement may start, continue or stop.
        // A rejected or uncertain observation is not a measured zero.
        action->currentLoad = {};
        timing.summarize (lifetime->owner.get(), action->currentLoad);
        auto next = prepared;
        next.pair.run = run; next.pair.take = take;
        std::shared_ptr<KirinSignalTrialOwner> node (
            kirin_hypha_product_next_cancelable (lifetime->owner.get(), &next, sizeof (next), static_cast<std::uint8_t> (observation), stageCancel.get()),
            kirin_hypha_signal_trial_destroy);
        if (! node) noteRustEnd(); // why Rust made no successor; 0 on a finished list
        // Let Rust latch the precise terminal reason too. No missing or
        // invalid proof may mint a successor or publish a completed result.
        if (observation != requiredObservation()
            || kirin_hypha_product_marker_changed (lifetime->owner.get()))
        {
            trip = observation == WitnessObservation::heard ? observation : WitnessObservation::invalid;
            noteWitnessTrip (live_compare::callbackWallNanos());
            revoke (WaitCause::witness);
            return {};
        }
        if (! node || ! live())
        {
            if (live()) wait_cause::registryLatch.note (WaitCause::nextStage);
            return {};
        }
        auto successor = std::make_unique<ProductPair> (next, preToken, postToken, slot, bank, witnesses);
        // Carry the observation requirement through manual and automatic
        // waits alike, without carrying a manual press to the next offer.
        successor->bindContinuity (continuityBoundary ? continuityBoundary : static_cast<Word> (last));
        if (! successor->prepareBoth (std::move (node), action, clock->stoppedWindow()) || ! live())
        {
            if (live()) wait_cause::registryLatch.note (WaitCause::nextStage);
            noteEnd (WaitCause::nextStage);
            return {};
        }
        return successor;
    }
