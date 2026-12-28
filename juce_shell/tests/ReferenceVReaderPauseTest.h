// Included inside v_direct_test.
inline void vDirectPausedBlind (const juce::File& root)
{
    withVersion (root, true, [] (auto& c, R& r, Device& d, auto&, auto& block, int& cursor, auto& feed)
    {
        require (c.startBlind (-22, -6), "start the trial on the original device");
        feed (true, false);
        require (c.selectBlindStimulus (1), "choose the first stimulus");
        for (int i = 0; i < 3; ++i) feed (true, false);
        const auto before = Access::blindFacts (r);
        require (before.stimulusOneAudibleFrames > 0, "first stimulus was heard");
        d.mount (true);
        Access::claim (r);
        auto& t = Access::ticket (r).value();
        feed (true, false);
        require (t.worker->waitPreparedForTest (t.probe.ticket), "replacement prepared");
        Access::prepare (r);
        require (t.staged.has_value(), "pause before publication");
        const auto serial = t.serial;
        auto* old = t.oldBank;
        c.observeTransport (cursor, true, false);
        c.observeAInput (block, cursor, true, false, true);
        c.renderSelectedB (block, cursor, true, true, true);
        require (Access::expire (r, serial, t.deadline + std::chrono::milliseconds (1)), "paused ticket expires");
        const auto retireBy = Access::Clock::now() + std::chrono::seconds (2);
        do { Access::poll (r); std::this_thread::yield(); } while (Access::ticket (r) && Access::Clock::now() < retireBy);
        require (!Access::ticket (r), "expired standby retired during the pause");
        const auto paused = Access::blindFacts (r);
        require (Access::blindActive (r) && paused.trialId == before.trialId
            && paused.assignmentCommitmentSha256 == before.assignmentCommitmentSha256
            && paused.stimulusOneAudibleFrames == before.stimulusOneAudibleFrames
            && paused.stimulusTwoAudibleFrames == before.stimulusTwoAudibleFrames, "pause preserves the trial and listening time");
        feed (true, false);
        Access::poll (r);
        feed (true, false);
        const auto end = Access::Clock::now() + std::chrono::seconds (2);
        do { Access::poll (r); std::this_thread::yield(); }
        while (&ctl::currentPagesFor (r, {}) == old && Access::Clock::now() < end);
        require (&ctl::currentPagesFor (r, {}) != old && Access::serial (r) == serial + 1
            && c.selectBlindStimulus (2), "the resumed trial adopts D2 with a fresh ticket");
        for (int i = 0; i < 3; ++i) feed (true, false);
        const auto after = Access::blindFacts (r);
        require (after.trialId == before.trialId && after.assignmentCommitmentSha256 == before.assignmentCommitmentSha256
            && after.stimulusTwoAudibleFrames > before.stimulusTwoAudibleFrames, "second stimulus heard in the original trial");
    }, false);
}

inline void vDirectOutsidePress (const juce::File& root)
{
    withVersion (root, true, [] (auto& c, R& r, Device&, auto&, auto&, int& cursor, auto& feed)
    {
        c.selectA();
        for (int i = 0; i < 4; ++i) feed (true, false);
        ctl::pinVersionStopPosition (r, cursor - 256, -48000, {});
        require (r.snapshot().auditionPages == ref::AuditionPageState::outsideSource, "confirmed position before the song");
        const auto serial = Access::serial (r);
        require (c.requestAudition (1, -22, -6), "press V with verified D2");
        c.servicePendingAudition (-22, -6, true);
        Access::poll (r);
        const auto view = c.snapshot().pendingAudition;
        require (view.stage == ref::PendingAuditionView::Stage::startFailed && view.reasonCode == "reference_position_outside_source"
            && !Access::ticket (r) && Access::serial (r) == serial, "outside press ends without a swap");
    });
}

inline void vDirectBlindPastEndKeepsTrial (const juce::File& root, bool race = false)
{
    withVersion (root, true, [race] (auto& c, R& r, Device& d, auto&, auto&, int& cursor, auto& feed)
    {
        require (c.startBlind (-22, -6), "start a trial on D1");
        feed (true, false);
        require (c.selectBlindStimulus (1), "listen to stimulus one");
        for (int i = 0; i < 3; ++i) feed (true, false);
        const auto before = Access::blindFacts (r);
        require (before.stimulusOneAudibleFrames > 0, "trial has earned credit");
        d.mount (true);
        Access::claim (r);
        auto& t = Access::ticket (r).value();
        const auto serial = t.serial;
        auto* old = t.oldBank;
        juce::AudioBuffer<float> outside (2, 256);
        const auto past = old->lengthInSamples() + 48000;
        for (int i = 0; i < 565; ++i) // >3 seconds at 48 kHz without stopping the DAW
        {
            const auto at = past + 256 * i;
            outside.clear();
            c.observeTransport (at, true, true);
            c.observeAInput (outside, at, true, true, true);
            c.renderSelectedB (outside, at, true, true, true);
        }
        const auto expiry = t.deadline + std::chrono::milliseconds (1);
        if (race)
        {
            const auto at = past + 256 * 565;
            outside.clear();
            c.observeTransport (at, true, true);
            require (Access::expire (r, serial, expiry) && t.plan.reads->cancelled.load()
                && Access::blindActive (r) && !Access::commit (r), "expiry cancels I/O but not the trial during observation");
            Access::poll (r);
            require (Access::ticket (r) && Access::blindActive (r), "do not retire the pending decision in a half-written callback");
            c.observeAInput (outside, at, true, true, true);
            c.renderSelectedB (outside, at, true, true, true);
        }
        else require (Access::expire (r, serial, expiry), "out-of-song ticket expires");
        const auto retireBy = Access::Clock::now() + std::chrono::seconds (2);
        do { Access::poll (r); std::this_thread::yield(); } while (Access::ticket (r) && Access::Clock::now() < retireBy);
        const auto end = Access::blindFacts (r);
        require (!Access::ticket (r) && Access::blindActive (r) && end.trialId == before.trialId
            && end.assignmentCommitmentSha256 == before.assignmentCommitmentSha256
            && end.stimulusOneAudibleFrames == before.stimulusOneAudibleFrames
            && end.stimulusTwoAudibleFrames == before.stimulusTwoAudibleFrames, "outside time doesn't invalidate or count");
        feed (true, false); // return to the recorded in-song position
        Access::poll (r);
        feed (true, false);
        const auto resumeBy = Access::Clock::now() + std::chrono::seconds (2);
        do { Access::poll (r); std::this_thread::yield(); }
        while (&ctl::currentPagesFor (r, {}) == old && Access::Clock::now() < resumeBy);
        require (&ctl::currentPagesFor (r, {}) != old && Access::serial (r) == serial + 1
            && c.selectBlindStimulus (2), "return inside and hear the other stimulus after adopting D2");
        for (int i = 0; i < 3; ++i) feed (true, false);
        const auto after = Access::blindFacts (r);
        require (after.trialId == before.trialId && after.assignmentCommitmentSha256 == before.assignmentCommitmentSha256
            && after.stimulusOneAudibleFrames >= before.stimulusOneAudibleFrames
            && after.stimulusTwoAudibleFrames > before.stimulusTwoAudibleFrames, "same trial now has credit for both");
    }, false);
}


// Exercise an accepted Library omission, not just a reader change under the same manifest.
inline void vDirectEndWhileWaiting (const juce::File& root)
{
    withVersion (root, true, [&] (auto& c, R& r, Device&, const auto& dry, auto& block, int& cursor, auto& feed)
    {
        for (int n = 0; n < 14; ++n) require (feed (true, false), "H1: settled normal V plays");
        c.setEditorPresented (true);
        require (c.selectVisualSlot (1), "H1: Version page is visible");
        const auto screen = c.snapshot();
        require (screen.blindEligible, "H1: live V is initially ready");
        juce::WaitableEvent entered, release;
        std::thread refill ([&] { Access::holdReader (r, entered, release); });
        const bool blocked = entered.wait (30000) && !c.snapshot().blindEligible;
        const auto id = blocked ? c.requestBlind (blindPress (screen), false, true) : 0;
        const bool waitingV = id && !c.startView().trial.valid() && r.outputSelected() && feed (true, false);
        int starts = 0;
        c.setAtBlindCommitForTest ([&] (bool before) { if (before) ++starts; });
        const bool ended = waitingV && c.endBlindRequest (id);
        release.signal();
        refill.join();
        require (ended && !c.auditionHeld() && !r.outputSelected(), "H1: numbered END relinquishes V and its resume claim");
        for (int n = 0; n < 16; ++n) feed (true, true); // Existing short return fade.
        for (int ch = 0; ch < 2; ++ch)
            for (int f = 0; f < 256; ++f)
                require (block.getSample (ch, f) == dry.getSample (ch, cursor - 256 + f),
                    "H1: every sample after the return fade is real dry A");
        require (starts == 0 && c.startView().id == 0 && c.outputSlot() == 0,
            "H1: releasing the reader never resurrects the canceled trial");
        c.setAtBlindCommitForTest ({});
    });
}

enum class BlindReattachCase { omission, sameVersion, differentVersion, expired, retainedPublication, closedEditor, readRetry, explicitEnd, callbackGapPastEnd };
inline void vDirectBlindManifestOmission (const juce::File& root,
                                          BlindReattachCase outcome = BlindReattachCase::omission)
{
    withVersion (root, true, [&] (auto& c, R& r, Device&, const auto& dry, auto& block, int& cursor, auto& feed)
    {
        ref::ReferenceStartIntent::Id request = 0;
        ref::ReferenceSessionIdentity initialTrial;
        if (outcome == BlindReattachCase::sameVersion)
        {
            const auto preparedGain = static_cast<float> (std::pow (10.0, Access::blindFacts (r).bGainDb / 20.0));
            const auto trackedGain = preparedGain * static_cast<float> (std::pow (10.0, -3.0 / 20.0));
            // V1 is a separately registered 24-bit WAV at 0.8x A, with zero delay.
            // Decode the actual reference rather than deriving its samples from A.
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            const auto v1 = root.getChildFile ("version-switch/version-1.wav");
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (v1));
            require (reader != nullptr && std::abs (reader->sampleRate - 48000.0) < 1.0e-6 && reader->numChannels == 2,
                "G3: independent decoder opens the registered 48-kHz stereo V1");
            const auto readV1 = [&] (int at) {
                std::vector<float> pcm;
                require (ref::readReferenceProbe (*reader, at, 256, 48000, 2, pcm),
                    "G3: independently decode the known aligned Version passage");
                return pcm;
            };
            Access::setTrackingGain (r, trackedGain);
            for (int n = 0; n < 14; ++n) require (feed (true, false), "settled normal V is audible");
            c.setEditorPresented (true);
            require (c.selectVisualSlot (1), "the Version page owns the live press");
            const auto screen = c.snapshot();
            require (screen.blindEligible, "G2: the visible page was ready before the press");
            juce::WaitableEvent entered, release;
            std::thread refill ([&] { Access::holdReader (r, entered, release); });
            const bool locked = entered.wait (30000);
            const bool blocked = locked && !c.snapshot().blindEligible;
            if (blocked) request = c.requestBlind (blindPress (screen), false, true);
            release.signal(); refill.join();
            require (blocked && request != 0 && r.outputSelected() && !c.startView().trial.valid(),
                "G2: transient reader contention accepts the live press without relinquishing V");
            require (feed (true, false), "G2: the armed press preserves the normal V output");
            ref::nextBlindSideForTest = 1; // First anonymous source is V, not dry A.
            const int last = cursor - 256;
            const auto normalV = readV1 (last);
            for (int f = 0; f < 256; ++f) for (int ch = 0; ch < 2; ++ch)
                require (std::abs (block.getSample (ch,f) - normalV[static_cast<size_t> (2 * f + ch)] * trackedGain) < 2.0e-5f,
                    "G3: normal playback at the prior block is actually settled at the tracked gain");
            juce::AudioBuffer<float> expected; expected.makeCopyOf (block);
            bool tested = false;
            c.setAtBlindCommitForTest ([&] (bool before) {
                if (before) return;
                // The trial now has a provisional receipt, but cannot replace
                // the normal gate. A distinct A level exposes any dry block.
                juce::AudioBuffer<float> input (2, 256);
                for (int ch = 0; ch < 2; ++ch) input.copyFrom (ch, 0, dry, ch, last, 256);
                input.applyGain (0.5f);
                require (c.renderSelectedB (input, last, true, true, true), "F2: provisional START keeps rendering the normal Version");
                for (int ch = 0; ch < 2; ++ch) for (int f = 0; f < 256; ++f)
                    require (std::abs (input.getSample (ch, f) - expected.getSample (ch, f)) < 1.0e-5f,
                        "F2: every sample matches the settled Version instead of jumping to dry A");
                tested = true;
            });
            c.servicePendingAudition (-22, -6, true);
            c.setAtBlindCommitForTest ({});
            initialTrial = c.startView().trial;
            require (tested && c.startView().id == request && initialTrial.valid(), "F2: the same press publishes exactly one trial");
            const auto fixedGain = static_cast<float> (std::pow (10.0, Access::blindFacts (r).bGainDb / 20.0));
            const auto blindV = readV1 (cursor);
            const auto earlySignal = std::any_of (blindV.begin(), blindV.begin() + 16,
                [] (float sample) { return std::abs (sample) > 0.005f; });
            require (std::abs (fixedGain - trackedGain) > 0.2f && earlySignal,
                "G3: audible first samples distinguish the tracked and fixed gains");
            require (feed (true, false), "G3: the first anonymous Version block is actually rendered");
            for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 256; ++i)
            {
                const auto fraction = juce::jmin (1.0f, i / 240.0f);
                const auto gain = trackedGain + (fixedGain - trackedGain) * fraction;
                const auto expectedPcm = blindV[static_cast<size_t> (2 * i + ch)] * gain;
                if (! (std::abs (block.getSample (ch,i) - expectedPcm) < 2.0e-5f))
                {
                    std::cerr << "G3: channel=" << ch << " frame=" << i << " sample=" << block.getSample (ch,i)
                              << " expected=" << expectedPcm << " rawV=" << blindV[static_cast<size_t> (2 * i + ch)]
                              << " oldGain=" << trackedGain << " fixedGain=" << fixedGain << '\n';
                    require (false, "G3: the first sample uses the last tracked gain, then all samples reach the fixed BLIND gain smoothly");
                }
            }
        }
        else require (c.startBlind (-22, -6), "start one trial on the original Version");
        feed (true, false);
        require (c.selectBlindStimulus (1), "select one stimulus before removal");
        for (int i = 0; i < 3; ++i) feed (true, false);
        const auto before = Access::blindFacts (r);
        require (before.stimulusOneAudibleFrames > 0 && before.stimulusTwoAudibleFrames == 0,
                 "only the first label was actually heard");

        const auto past = ctl::currentPagesFor (r, {}).lengthInSamples() + 48000;
        const auto path = root.getChildFile ("version-switch/library/manifest.json");
        auto manifest = juce::JSON::parse (path);
        require (manifest.getDynamicObject() != nullptr && manifest["versions"].getArray() != nullptr,
                 "read the live synthetic fixture manifest");
        auto entries = *manifest["versions"].getArray();
        const auto activeId = r.snapshot().presetId;
        int remove = -1;
        for (int i = 0; i < entries.size(); ++i)
            if (entries[i]["entry_id"].toString() == activeId) { remove = i; break; }
        require (remove >= 0, "the accepted publication names the selected Version");
        const auto original = entries;
        entries.remove (remove);
        manifest.getDynamicObject()->setProperty ("versions", entries);
        manifest.getDynamicObject()->setProperty ("revision", int (manifest["revision"]) + 1);
        require (writeJson (path, manifest), "withdraw just the selected entry");
        ctl::refreshOnlyFor (r, {});
        for (int label : { 1, 2 })
        {
            c.selectBlindStimulus (label);
            for (int i = 0; i < 3; ++i) feed (true, false);
            const auto held = Access::blindFacts (r);
            require (Access::blindActive (r) && held.trialId == before.trialId
                && held.assignmentCommitmentSha256 == before.assignmentCommitmentSha256
                && held.stimulusOneAudibleFrames == before.stimulusOneAudibleFrames
                && held.stimulusTwoAudibleFrames == 0 && !c.revealBlind(),
                "the same trial waits without credit for fallback A or unlocking REVEAL");
        }
        if (outcome == BlindReattachCase::omission) return;
        require (Access::reportSyntheticMediaAbsent (r), "media observation belongs to the accepted omission");
        if (outcome == BlindReattachCase::expired)
        {
            require (Access::ageReattachPastDeadline (r), "advance the monotonic deadline independently");
            ctl::refreshOnlyFor (r, {});
            require (!Access::blindWaiting (r) && !Access::blindActive (r),
                     "expiry terminates the original trial");
        }
        if (outcome == BlindReattachCase::closedEditor)
            c.cancelVersionMediaReattach();
        if (outcome == BlindReattachCase::explicitEnd)
        {
            c.endBlind();
            require (!r.versionReattachWaiting() && !Access::blindWaiting (r)
                && !c.snapshot().versionMediaWaiting && !Access::blindActive (r),
                "END clears only this trial and immediately removes the wait from normal V");
        }
        if (outcome != BlindReattachCase::differentVersion)
        {
            manifest.getDynamicObject()->setProperty ("versions", original);
            manifest.getDynamicObject()->setProperty ("revision", int (manifest["revision"]) + 1);
            require (writeJson (path, manifest), "republish the same verified receipt after absence");
        }
        if (outcome == BlindReattachCase::readRetry)
        {
            struct Reset { ~Reset() { rev::persistentPathFailureForTest.store (false); } } reset;
            rev::persistentPathFailureForTest.store (true);
            for (int i = 0; i < 4 && r.snapshot().rejectionCode != "reference_source_read_failed"; ++i)
            {
                ctl::refreshOnlyFor (r, {});
                ctl::waitSourceCheckFor (r, {});
            }
            require (r.snapshot().rejectionCode == "reference_source_read_failed" && Access::blindWaiting (r)
                     && Access::blindFacts (r).trialId == before.trialId, "transient re-read fails without discarding the round");
            rev::persistentPathFailureForTest.store (false);
            Access::retryMediaPathNow (r);
        }
        if (outcome == BlindReattachCase::retainedPublication)
        {
            // The new receipt is accepted, but the physical reader proof has
            // not completed on this first polling turn.
            ctl::refreshOnlyFor (r, {});
            const auto backup = path.getSiblingFile ("saved-manifest.json");
            require (path.moveFileTo (backup), "temporarily remove only the fixture publication");
            for (int i = 0; i < 20; ++i)
            {
                feed (true);
                ctl::waitBehindWorkerFor (r, {});
                require (Access::blindWaiting (r) && Access::blindFacts (r).stimulusTwoAudibleFrames == 0,
                         "retained accepted revision may not restore output while current publication is missing");
            }
            require (backup.moveFileTo (path), "restore current fixture publication");
        }
        if (outcome == BlindReattachCase::callbackGapPastEnd)
        {
            require (Access::blindWaiting (r), "the same trial awaits the remounted Version");
            const auto waiting = Access::blindFacts (r);
            juce::AudioBuffer<float> outside (2, 256);
            outside.clear();
            c.observeTransport (past, true, true);
            c.observeAInput (outside, past, true, true, true);
            c.renderSelectedB (outside, past, true, true, true);
            auto& worker = Access::ordinaryWorker (r);
            require (!worker.isThreadRunning(), "the fixture controls ordinary worker startup");
            ref::resetReferenceTestCaptureTurns (&r);
            require (worker.startThread (juce::Thread::Priority::normal), "start the ordinary Version worker");
            const auto reached = ref::waitForReferenceTestCaptureTurns (&r, 56);
            require (worker.stopThread (3000), "join the ordinary worker before inspecting the trial");
            ref::resetReferenceTestCaptureTurns (nullptr);
            require (reached, "worker executed at least 55 turns without audio callbacks");
            const auto held = Access::blindFacts (r);
            require (Access::blindActive (r) && held.trialId == before.trialId
                && held.assignmentCommitmentSha256 == before.assignmentCommitmentSha256
                && held.stimulusOneAudibleFrames == before.stimulusOneAudibleFrames
                && held.stimulusTwoAudibleFrames == before.stimulusTwoAudibleFrames
                && held.aGainDb == waiting.aGainDb && held.bGainDb == waiting.bGainDb
                && held.pendingStimulus == waiting.pendingStimulus,
                "the out-of-song heartbeat gap preserves the original Blind trial without listening credit");
        }
        // Keep feeding the real input, with normal worker service. No output
        // flags or reader identity are forced by the simulated observation.
        const bool positive = outcome == BlindReattachCase::sameVersion || outcome == BlindReattachCase::retainedPublication
            || outcome == BlindReattachCase::readRetry || outcome == BlindReattachCase::callbackGapPastEnd;
        const int end = cursor + 1300 * 256;
        do
        {
            feed (true);
            ctl::waitBehindWorkerFor (r, {});
            if (!positive && cursor > end - 1250 * 256) break;
        } while (Access::blindWaiting (r) && cursor < end);
        if (positive)
        {
            require (!Access::blindWaiting (r) && Access::blindActive (r),
                     "reopen and align the same Version without restarting the trial");
            require (c.selectBlindStimulus (2), "hear the previously unheard label");
            for (int i = 0; i < 4; ++i) feed (true);
            const auto after = Access::blindFacts (r);
            require (after.trialId == before.trialId
                && after.assignmentCommitmentSha256 == before.assignmentCommitmentSha256
                && after.stimulusTwoAudibleFrames > 0, "same trial records real listening after reattachment");
            if (outcome == BlindReattachCase::sameVersion)
            {
                require (c.selectBlindStimulus (1), "F1: select Version after physical reattachment");
                for (int i = 0; i < 12; ++i) require (feed (true), "F1: the original trial renders on the new reader");
                const auto resumed = Access::blindSession (r);
                require (resumed.sequence == initialTrial.sequence && resumed.outputGateToken == initialTrial.outputGateToken
                    && resumed.auditionEpoch != initialTrial.auditionEpoch && c.startView().id == request
                    && Access::blindFacts (r).stimulusOneAudibleFrames > before.stimulusOneAudibleFrames,
                    "F1: the same numbered trial heard V with the verified replacement epoch");
                require (c.endBlindRequest (request), "F1: numbered END succeeds after the verified reader renewal");
                for (int i = 0; i < 160 && r.hasOutputPath(); ++i) feed (true);
                const int a = cursor;
                require (!feed (true) && !r.hasOutputPath() && c.startView().id == 0, "F1: END releases the role");
                for (int ch = 0; ch < 2; ++ch) for (int f = 0; f < 256; ++f)
                    require (block.getSample (ch, f) == dry.getSample (ch, a + f), "F1: END restores every A sample after its ramp");
                require (c.reserveLocalBlind(), "F1: the previous output gate really is released");
                c.releaseLocalBlind (0);
            }
            if (outcome == BlindReattachCase::callbackGapPastEnd)
            {
                for (const auto label : { 1, 2 })
                {
                    require (c.selectBlindStimulus (label), "choose a label in the same resumed trial");
                    for (int i = 0; i < 600; ++i) feed (true);
                }
                require (Access::blindFacts (r).trialId == before.trialId
                    && c.answerBlind (1) && c.revealBlind(), "answer the same trial after hearing both labels");
            }
        }
        else if (outcome == BlindReattachCase::differentVersion)
            require (Access::blindWaiting (r) && Access::blindFacts (r).stimulusTwoAudibleFrames == 0,
                     "the other published Version cannot replace the missing one");
        else
            require (!Access::blindActive (r) && !Access::blindWaiting (r),
                     "a late eligible publication cannot resurrect a closed or expired trial");
    }, false, 16);
}
