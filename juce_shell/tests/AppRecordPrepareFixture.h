// Included in GuardTest. Exercise the real paired Record and timer path.
    struct RingClock final : juce::AudioPlayHead
    {
        std::int64_t samples = 0;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setIsPlaying (true);
            info.setTimeInSamples (samples);
            info.setKirinVst3StopContextPresent (true);
            info.setKirinVst3TransportContextPresent (true);
            info.setKirinAuxiliaryClockSource (1);
            info.setKirinAuxiliaryClockSamples (samples);
            return info;
        }
    };
   #if defined (KIRIN_HYPHA_APP_REF_TRIAL) && (defined (__APPLE__) || defined (_WIN32))
    // What a held format stopped is back once the hold is released by going back to the engine's own format.
    static bool verifyHeldServicesReturn()
    {
        RingClock clock;
        auto pre = make (Processor::Role::Pre);
        pre->setPlayHead (&clock);
        LiveTimingFixtureAccess::enableFixtureWrites (*pre);
        const auto ringTakesPcm = [&]
        {
            const auto mapping = LiveTimingFixtureAccess::publishedRing (*pre);
            if (! mapping || mapping->ring() == nullptr) return false;
            auto& header = mapping->ring()->header;
            header.demand.store (1);
            clock.samples += 4096;
            juce::AudioBuffer<float> audio (2, 512);
            audio.clear();
            juce::MidiBuffer midi;
            pre->processBlock (audio, midi);
            return header.writeEnd.load() == clock.samples + 512;
        };
        const auto running = [&]
        { return ringTakesPcm() && LiveTimingFixtureAccess::localBlindCaptureRunning (*pre); };
        auto& request = LiveTimingFixtureAccess::heldFormat (*pre);
        const auto couldNotBuild = [&]
        {
            pre->prepareToPlay (0.5, 512);
            return request.held && ! LiveTimingFixtureAccess::publishedRing (*pre)
                && ! LiveTimingFixtureAccess::localBlindCaptureRunning (*pre);
        };
        bool ok = running() && couldNotBuild();
        pre->prepareToPlay (48000, 512); // the host's own prepare reuses the engine
        ok = ok && ! request.held && running() && couldNotBuild();
        request.sampleRate = 48000.0; request.retryAtMs = 0.0;
        LiveTimingFixtureAccess::applyAfterRecord (*pre); // the timer's staged reuse
        ok = ok && ! request.held && running();
        request.hold (48000.0, 512); // Record held another format and the host has since asked for this one again
        LiveTimingFixtureAccess::applyAfterRecord (*pre);
        ok = ok && ! request.held && running();
        // The ring cannot be created while another owner holds its claim: the timer tries only the ring again.
        std::uint64_t key = 0;
        if (const auto mapping = LiveTimingFixtureAccess::publishedRing (*pre)) key = mapping->key();
        ok = ok && key != 0 && couldNotBuild();
        {
            hypha::live_compare::SharedRingMapping otherOwner;
            ok = ok && otherOwner.create (key, 48000);
            pre->prepareToPlay (48000, 512);
            ok = ok && ! request.held && ! LiveTimingFixtureAccess::publishedRing (*pre)
                && LiveTimingFixtureAccess::preRingMissing (*pre);
        }
        const auto* const engine = LiveTimingFixtureAccess::engine (*pre);
        LiveTimingFixtureAccess::service (*pre); // not before its second is over
        ok = ok && ! LiveTimingFixtureAccess::publishedRing (*pre);
        LiveTimingFixtureAccess::preRingRetryNow (*pre);
        LiveTimingFixtureAccess::service (*pre);
        ok = ok && running() && ! LiveTimingFixtureAccess::preRingMissing (*pre)
            && LiveTimingFixtureAccess::engine (*pre) == engine;
        pre->setPlayHead (nullptr);
        pre->releaseResources();
        return ok;
    }
   #endif
    // Record ends between the two reads of one prepare: the change is still held, so the timer stops the old capture.
    static bool verifyRecordEndsInPrepare (Processor& post)
    {
       #if defined (KIRIN_HYPHA_APP_REF_TRIAL) && (defined (__APPLE__) || defined (_WIN32))
        if (! post.isRecording() || ! LiveTimingFixtureAccess::localBlindCaptureRunning (post)) return false;
        static Processor* ending = nullptr; // the hook is a plain function pointer
        ending = &post;
        hypha::live_compare::afterAlignFormatChangeForTest = [] { ending->stopPair(); };
        post.prepareToPlay (44100, 512);
        hypha::live_compare::afterAlignFormatChangeForTest = nullptr;
        if (post.isRecording() || ! LiveTimingFixtureAccess::heldForRecord (post)
            || LiveTimingFixtureAccess::appFacts (post).hostRateHz != 48000)
            return false;
        LiveTimingFixtureAccess::applyAfterRecord (post);
        return ! LiveTimingFixtureAccess::heldForRecord (post)
            && ! LiveTimingFixtureAccess::localBlindCaptureRunning (post) // started again at the new rate by the enable
            && LiveTimingFixtureAccess::appFacts (post).hostRateHz == 44100;
       #else
        post.stopPair();
        return true;
       #endif
    }
    // While the engine is being swapped, releaseResources waits instead of reading a handle that may be destroyed.
    static bool verifyReleaseWaitsForEngine (Processor& post)
    {
       #if defined (KIRIN_HYPHA_APP_REF_TRIAL) && (defined (__APPLE__) || defined (_WIN32))
        juce::WaitableEvent entered, done { true };
        std::thread releaser;
        bool early = true, reached = false;
        {
            const juce::ScopedLock swapping (LiveTimingFixtureAccess::engineOwnership (post));
            releaser = std::thread ([&] { entered.signal(); post.releaseResources(); done.signal(); });
            reached = entered.wait (5000);
            early = done.wait (500);
        }
        releaser.join();
        return reached && ! early && done.wait (0);
       #else
        juce::ignoreUnused (post);
        return true;
       #endif
    }
    static bool verifyRecordRelease (Processor& post)
    {
       #if defined (KIRIN_HYPHA_APP_REF_TRIAL) && (defined (__APPLE__) || defined (_WIN32))
        const auto before = LiveTimingFixtureAccess::appFacts (post);
        post.prepareToPlay (44100, 512);
        const auto held = LiveTimingFixtureAccess::appFacts (post);
        if (! post.isRecording() || ! LiveTimingFixtureAccess::heldForRecord (post)
            || held.hostRateHz != 48000 || held.hostFormatGeneration == before.hostFormatGeneration)
            return false;
        post.stopPair();
        // No engine can be built for this request: nothing is applied, the change stays held and is tried again later.
        auto& request = LiveTimingFixtureAccess::heldFormat (post);
        const auto* const engine = LiveTimingFixtureAccess::engine (post);
        request.sampleRate = 0.5; // a rate, but none an engine can be built for
        LiveTimingFixtureAccess::applyAfterRecord (post);
        if (! request.held || ! post.measurementFormatHeld() || request.retryAtMs <= 0.0 || engine == nullptr
            || LiveTimingFixtureAccess::engine (post) != engine)
            return false;
        request.sampleRate = 44100.0;
        LiveTimingFixtureAccess::applyAfterRecord (post);
        if (! request.held) return false; // not before its second is over
        request.retryAtMs = 0.0;
        LiveTimingFixtureAccess::applyAfterRecord (post);
        const auto released = LiveTimingFixtureAccess::appFacts (post);
        if (LiveTimingFixtureAccess::heldForRecord (post) || released.hostRateHz != 44100
            || released.hostFormatGeneration == held.hostFormatGeneration || released.aEpoch)
            return false;
        // The same when the host's own prepare cannot build one: the old engine stays, nothing is asked of Record, and the
        // timer builds it once that works.
        const auto* const kept = LiveTimingFixtureAccess::engine (post);
        post.prepareToPlay (0.5, 512);
        if (! request.held || ! post.measurementFormatHeld() || request.retryAtMs <= 0.0 || post.isRecording()
            || kept == nullptr || LiveTimingFixtureAccess::engine (post) != kept)
            return false;
        request.sampleRate = 48000.0; request.retryAtMs = 0.0;
        LiveTimingFixtureAccess::applyAfterRecord (post);
        if (request.held || post.measurementFormatHeld() || LiveTimingFixtureAccess::appFacts (post).hostRateHz != 48000)
            return false;
        if (! verifyHeldServicesReturn()) return false;
       #else
        post.stopPair();
       #endif
        return ! post.isRecording();
    }
