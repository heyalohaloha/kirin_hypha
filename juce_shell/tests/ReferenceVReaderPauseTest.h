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
enum class BlindReattachCase { omission, sameVersion, differentVersion, expired, retainedPublication, closedEditor, readRetry, explicitEnd };
inline void vDirectBlindManifestOmission (const juce::File& root,
                                          BlindReattachCase outcome = BlindReattachCase::omission)
{
    withVersion (root, true, [&] (auto& c, R& r, Device&, auto&, auto&, int& cursor, auto& feed)
    {
        require (c.startBlind (-22, -6), "start one trial on the original Version");
        feed (true, false);
        require (c.selectBlindStimulus (1), "select one stimulus before removal");
        for (int i = 0; i < 3; ++i) feed (true, false);
        const auto before = Access::blindFacts (r);
        require (before.stimulusOneAudibleFrames > 0 && before.stimulusTwoAudibleFrames == 0,
                 "only the first label was actually heard");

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
        // Keep feeding the real input, with normal worker service. No output
        // flags or reader identity are forced by the simulated observation.
        const bool positive = outcome == BlindReattachCase::sameVersion || outcome == BlindReattachCase::retainedPublication
            || outcome == BlindReattachCase::readRetry;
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
        }
        else if (outcome == BlindReattachCase::differentVersion)
            require (Access::blindWaiting (r) && Access::blindFacts (r).stimulusTwoAudibleFrames == 0,
                     "the other published Version cannot replace the missing one");
        else
            require (!Access::blindActive (r) && !Access::blindWaiting (r),
                     "a late eligible publication cannot resurrect a closed or expired trial");
    }, false, 16);
}
