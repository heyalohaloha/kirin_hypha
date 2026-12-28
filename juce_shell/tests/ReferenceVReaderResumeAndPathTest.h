// Included inside v_direct_test.
inline thread_local std::function<void()> advanceDuringFinalPathProof;
inline void vDirectSwapPublishesAfterPathCheckAdvancesCallback (const juce::File& root)
{
    withVersion (root, true, [] (auto&, R& r, Device&, auto&, auto&, int& cursor, auto& feed)
    {
        staged (r, feed);
        const auto serial = Access::serial (r);
        auto& t = *Access::ticket (r);
        const auto oldCursor = cursor;
        int callbacks = 0;
        advanceDuringFinalPathProof = [&] { feed (false, false); ++callbacks; };
        ref::DevicePagePreparation::beforePathCheckForTest.store (+[] {
            if (advanceDuringFinalPathProof) advanceDuringFinalPathProof();
        });
        struct Reset
        {
            ~Reset()
            {
                ref::DevicePagePreparation::beforePathCheckForTest.store (nullptr);
                advanceDuringFinalPathProof = {};
            }
        } reset;
        require (Access::awaitCommit (r) && callbacks > 0 && cursor > oldCursor,
                 "the final path proof spans a newer ready callback");
        require (&ctl::currentPagesFor (r, {}) == t.standby && !Access::commit (r)
            && Access::serial (r) == serial, "publish the same swap exactly once");
    });
}

inline void vResumeAfterReattachPlaysD2 (const juce::File& root, bool pastEnd = false, bool expiryOutside = false, bool readerFails = false)
{
    withVersion (root, true, [pastEnd, expiryOutside, readerFails] (auto& c, R& r, Device& d, auto&, auto& block, int& cursor, auto& feed)
    {
        auto* old = &ctl::currentPagesFor (r, {});
        const auto gainDb = r.snapshot().appliedGainDb;
        const auto gain = std::pow (10.0, gainDb / 20.0);
        const auto serial = Access::serial (r);
        c.observeTransport (cursor, true, false);
        c.observeAInput (block, cursor, true, false, true);
        c.renderSelectedB (block, cursor, true, true, true);
        require (r.hasHeldSelection() && !r.outputSelected(), "pause holds V without playing");
        ctl::service (c);
        c.servicePendingAudition (-32, -16, true);
        d.mount (true);
        if (pastEnd)
        {
            const auto past = old->lengthInSamples() + 48000;
            for (int i = 0; i < 750; ++i)
            {
                const auto at = past + 256 * i;
                block.clear();
                c.observeTransport (at, true, true);
                c.observeAInput (block, at, true, true, true);
                c.renderSelectedB (block, at, true, true, true);
                c.servicePendingAudition (-32, -16, true);
                Access::poll (r);
                require (!Access::ticket (r) && Access::serial (r) == serial,
                         "four seconds outside the Version never starts an expiring swap");
            }
            require (r.hasHeldSelection(), "past the end conserves the held Version and gain");
        }
        if (expiryOutside)
        {
            // Start the held intent within V, let the bank claim but not
            // publish, then move beyond the source before its deadline.
            cursor = 6 * 48000;
            feed (true, false);
            c.servicePendingAudition (-32, -16, true, 1.0);
            const juce::File failingHelper ("/usr/bin/false");
            struct ResetHelper { ~ResetHelper() { rev::DeviceIO::helperForTest.store (nullptr); } } resetHelper;
            if (readerFails) rev::DeviceIO::helperForTest.store (&failingHelper);
            Access::claim (r);
            auto& swap = Access::ticket (r).value();
            require (swap.serial == serial + 1 && &ctl::currentPagesFor (r, {}) == old,
                     "held resume has an uncommitted in-range exchange");
            if (readerFails)
            {
                require (swap.worker && swap.worker->waitIdleForTest(), "the failed open terminated");
                require (swap.worker->tryObserve (swap.probe.ticket, swap.probe.identity, swap.plan.position)
                    == ref::DevicePagePreparation::State::unavailable && swap.plan.reads->unavailable.load()
                    && !swap.probe.identity.next.authority->unavailable.load(), "only this worker failed; device monitoring is healthy");
                rev::DeviceIO::helperForTest.store (nullptr);
            }
            const auto at = old->lengthInSamples() + 48000;
            block.clear();
            c.observeTransport (at, true, true);
            c.observeAInput (block, at, true, true, true);
            c.renderSelectedB (block, at, true, true, true);
            c.servicePendingAudition (-32, -16, true, 5.0);
            const auto waitReason = c.snapshot().pendingAudition.reasonCode;
            require (waitReason == "reference_resume_outside_version" || waitReason == "reference_resume_realign_version",
                     "the out-of-range candidate waits on position, not the page timer");
            require (Access::expire (r, swap.serial, swap.deadline + std::chrono::milliseconds (1))
                && swap.plan.reads->cancelled.load(), "only the expired I/O is cancelled");
            if (readerFails)
            {
                for (int cycle = 0; cycle < 2; ++cycle)
                {
                    const auto position = at + (cycle + 1) * 256;
                    block.clear();
                    c.observeTransport (position, true, true);
                    c.observeAInput (block, position, true, true, true);
                    c.renderSelectedB (block, position, true, true, true);
                    c.servicePendingAudition (-32, -16, true, 6.0 + cycle);
                    const auto snapshot = c.snapshot();
                    require (snapshot.pendingAudition.reasonCode == "reference_audio_read_failed"
                        && !snapshot.pendingAudition.waiting() && !r.hasHeldSelection(),
                        "the known decoder failure ends V resume and persists across pending-service cycles");
                    hypha::reference_ui::State ui;
                    ui.pendingAudition = snapshot.pendingAudition;
                    ui.separateComparisons = snapshot.separateComparisons;
                    ui.libraryReceived = snapshot.libraryReceived;
                    ui.transportPlaying = snapshot.transportPlaying;
                    ui.comparisonSlot = snapshot.comparisonSlot;
                    ui.audibleComparisonSlot = snapshot.audibleComparisonSlot;
                    ui.bSelected = snapshot.bSelected;
                    const auto line = hypha::reference_ui::referenceStatusLine (ui);
                    require (line.kind == hypha::reference_ui::StatusKind::unable
                        && line.text == "V STOPPED / AUDIO READ FAILED / CHECK THE FILE IN KIRIN OS",
                        "both final status updates explain the read failure and the way to check the file");
                }
                return;
            }
            const auto retireBy = Access::Clock::now() + std::chrono::seconds (2);
            do { Access::poll (r); std::this_thread::yield(); }
            while (Access::ticket (r) && Access::Clock::now() < retireBy);
            require (!Access::ticket (r) && r.hasHeldSelection()
                && c.snapshot().pendingAudition.waiting(), "out-of-range expiry retains the held intent");
        }
        cursor = 7 * 48000;
        require (!old->readyAt (cursor, 256) && !feed (true, false), "D1 never had the resumed page");
        const auto until = Access::Clock::now() + std::chrono::seconds (2);
        do
        {
            c.servicePendingAudition (-32, -16, true);
            Access::poll (r);
            // Acknowledge the retirement reservation made after the first
            // resumed callback, without advancing out of this seek passage.
            const auto position = cursor;
            feed (true, false);
            cursor = position;
            std::this_thread::yield();
        }
        while (!r.outputSelected() && Access::Clock::now() < until);
        require (&ctl::currentPagesFor (r, {}) != old && r.outputSelected()
            && Access::serial (r) == serial + (expiryOutside ? 2 : 1), "the held V publishes D2 without another press");
        for (int i = 0; i < 3; ++i) require (feed (true, false), "resumed Version plays");
        juce::AudioFormatManager formats; formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> decoder (formats.createReaderFor (juce::File (d.source.absolutePath)));
        std::vector<float> expected;
        require (decoder && r.snapshot().appliedGainDb == gainDb
            && ref::readReferenceProbe (*decoder, cursor - 256, 256, 48000, 2, expected), "held gain and D2 PCM");
        for (int i = 0; i < 256; ++i) for (int ch = 0; ch < 2; ++ch)
            require (std::abs (block.getSample (ch, i) - expected[2*i+ch] * gain) < 1.e-4, "resumed PCM at held gain");
    }, false);
}

inline juce::WaitableEvent privateProofEntered {true}, privateProofMayReturn, privateProofExited;

inline void vNormalManifestReattach (const juce::File& root, bool expired, bool repeated = false, bool retained = false,
                                     bool copyRequired = false, int afterGrant = 0, bool nextPublication = false,
                                     int privateCopyCase = 0)
{
    withVersion (root, privateCopyCase != 2 && privateCopyCase != 3 && privateCopyCase != 4, [&] (auto& c, R& r, Device& device, auto& a, auto& block, int& cursor, auto& feed)
    {
        const auto gainDb = r.snapshot().appliedGainDb;
        const auto pin = ctl::currentPagesFor (r, {}).openGeneration();
        const auto stop = [&]
        {
            c.observeTransport (cursor, true, false);
            c.observeAInput (block, cursor, true, false, true);
            c.renderSelectedB (block, cursor, true, true, true);
        };
        stop();
        ctl::service (c);
        c.servicePendingAudition (-32, -16, true);
        require (c.snapshot().pendingAudition.waiting() && !r.outputSelected(),
                 "an ordinary stopped transport creates its original resume reservation");
        const auto path = root.getChildFile ("version-switch/library/manifest.json");
        auto manifest = juce::JSON::parse (path);
        require (manifest.getDynamicObject() && manifest["versions"].getArray(), "read the fixture Version manifest");
        const auto original = *manifest["versions"].getArray();
        auto changed = original;
        const auto activeId = r.snapshot().presetId;
        int remove = -1;
        for (int i = 0; i < changed.size(); ++i)
            if (changed[i]["entry_id"].toString() == activeId) { remove = i; break; }
        require (remove >= 0, "retain only the other entries during absence");
        changed.remove (remove);
        const auto publish = [&] (const juce::Array<juce::var>& entries)
        {
            manifest.getDynamicObject()->setProperty ("versions", entries);
            manifest.getDynamicObject()->setProperty ("revision", int (manifest["revision"]) + 1);
            require (writeJson (path, manifest), "publish this Version generation");
            ctl::refreshOnlyFor (r, {});
        };
        publish (changed);
        c.servicePendingAudition (-32, -16, true);
        require (r.versionReattachWaiting() && !r.outputSelected() && Access::reportSyntheticMediaAbsent (r),
                 "stale stop reservation cannot consume the independent media wait");
        if (copyRequired)
        {
            static std::atomic<int> entered;
            struct Guard
            {
                ~Guard()
                {
                    rev::reattachPrivateCopyOnlyForTest.store (false);
                    rev::sourcePageOpenHookForTest.store (nullptr);
                    rev::sourceInitialFormatOpenHookForTest.store (nullptr);
                }
            } guard;
            entered.store (0);
            rev::reattachPrivateCopyOnlyForTest.store (true);
            const auto countOpen = +[] (const ref::RuntimeSource&) { ++entered; };
            rev::sourcePageOpenHookForTest.store (countOpen);
            rev::sourceInitialFormatOpenHookForTest.store (countOpen);
            publish (original);
            for (int i = 0; i < 24 && r.snapshot().rejectionCode != "reference_reattach_choose_source"; ++i)
            {
                ctl::waitSourceCheckFor (r, {});
                ctl::refreshOnlyFor (r, {});
            }
            require (r.snapshot().rejectionCode == "reference_reattach_choose_source" && !r.versionReattachWaiting()
                && !r.outputSelected() && entered.load() == 0, "without private copy the auto path never opens a direct reader");
            ctl::refreshOnlyFor (r, {});
            require (r.snapshot().rejectionCode == "reference_reattach_choose_source", "wait for explicit choice, not repeated reads");
            const auto choice = activeId + "/" + activeId + "/" + activeId;
            require (!c.selectVersion (choice, true) && c.selectVersion (choice), "only explicit Version choice unlocks retry");
            cursor = 7 * 48000;
            for (int i = 0; i < 20; ++i)
            {
                require (!feed (true), "the selected Version still waits for the ordinary audition press");
                ctl::waitBehindWorkerFor (r, {});
            }
            require (c.requestAudition (1, -22, -6), "manually audition the selected Version");
            bool heard = false;
            for (int i = 0; i < 1100 && !heard; ++i)
            {
                heard = feed (true);
                ctl::waitBehindWorkerFor (r, {});
            }
            // A still-valid ordinary direct reader may be reused after the explicit choice.
            // Only the automatic branch is required to make no open calls.
            const auto failure = "only manual recovery sounds; ready=" + juce::String (int (c.snapshot().versionReady))
                + ", reason=" + r.snapshot().rejectionCode + ", opens=" + juce::String (entered.load());
            require (heard, failure.toRawUTF8());
            return;
        }
        auto restored = original;
        auto expectedPath = juce::File (device.source.absolutePath);
        struct PrivatePolicy
        {
            bool previous = rev::reattachPrivateCopyOnlyForTest.load();
            ~PrivatePolicy() { rev::reattachPrivateCopyOnlyForTest.store (previous); }
        } privatePolicy;
        if (privateCopyCase != 0) rev::reattachPrivateCopyOnlyForTest.store (true);
        if (privateCopyCase == 4)
        {
            require (rev::snapshotCache().prepared (device.source)->hasPrivateCopy(), "the starting reader owns a private copy");
            rev::snapshotFreeBytesForTest.store (0); // A second private copy is now impossible.
        }
        if (privateCopyCase == 1)
        {
            // New mount path with a freshly published receipt for the same Version bytes.
            rev::snapshotFreeBytesForTest.store (-1);
            expectedPath = expectedPath.getSiblingFile ("remounted-version.wav");
            const auto next = hypha::tests::version_formats::publish (path.getParentDirectory().getParentDirectory(),
                a, 48000, false, 0, 1, 0.0f, expectedPath);
            const auto newEntry = next["versions"][0];
            require (newEntry["entry_id"].toString() == activeId, "alternate path republishes the exact Version identity");
            restored.set (remove, newEntry);
        }
        publish (restored);
        if (privateCopyCase == 2)
        {
            require (privateProofEntered.wait (30000), "automatic copy verification reached the blocked storage path");
            require (!r.outputSelected(), "a pending proof allows no audio");
            return; // Destroy the real fixture controller while the independent worker is blocked.
        }
        if (privateCopyCase == 3)
        {
            Access::waitForPrivateCopy (r);
            for (int i = 0; i < 8 && r.snapshot().rejectionCode != "reference_source_read_failed"; ++i)
            {
                ctl::refreshOnlyFor (r, {});
                Access::waitForPrivateCopy (r);
            }
            require (r.snapshot().rejectionCode == "reference_source_read_failed"
                && !r.outputSelected(), "a released worker result still gives its exact owned failure");
            return;
        }
        for (int i = 0; i < 24 && !r.hasHeldSelection(); ++i)
        {
            ctl::waitSourceCheckFor (r, {});
            if (privateCopyCase == 1 || privateCopyCase == 4) Access::waitForPrivateCopy (r);
            ctl::refreshOnlyFor (r, {});
            stop();
        }
        require (r.hasHeldSelection() && !r.versionReattachWaiting()
                 && ctl::currentPagesFor (r, {}).openGeneration() != pin && !r.outputSelected(),
                 "prepare a fresh reader but keep A while transport is stopped");
        if (repeated)
        {
            const auto originalDeadline = Access::advanceBoundVersionClock (r, std::chrono::seconds (60));
            require (originalDeadline.has_value(), "prepared but unheard V owns the original deadline");
            publish (changed);
            require (Access::pendingExpiry (r) == originalDeadline, "second omission cannot extend the original deadline");
            require (Access::ageReattachPastDeadline (r), "simulate return after that first deadline");
            publish (original);
            expired = true;
        }
        else if (expired) require (Access::ageBoundVersionPastDeadline (r), "keep the original deadline on prepared gain");
        if (retained)
        {
            const auto backup = path.getSiblingFile ("normal-saved-manifest.json");
            require (path.moveFileTo (backup), "temporarily remove the current Version publication");
            ctl::refreshOnlyFor (r, {});
            const auto generation = r.normalSelectionTicket();
            const auto identity = r.heldPlaybackIdentity();
            require (identity.isNotEmpty(), "retain original gain identity without authorizing output");
            for (int i = 0; i < 30; ++i)
            {
                require (!feed (true) && !r.outputSelected(), "cached publication alone never sounds V");
                ctl::waitBehindWorkerFor (r, {});
            }
            require (generation != 0 && backup.moveFileTo (path), "restore the same checked current publication");
            ctl::refreshOnlyFor (r, {});
        }
        if (nextPublication)
        {
            auto next = original;
            require (next.size() > 1, "provide an unrelated catalog entry to change");
            next.remove (remove == 0 ? 1 : 0);
            publish (next);
        }
        cursor = 7 * 48000;
        if (afterGrant != 0)
        {
            const auto count = Access::heard (r);
            for (int i = 0; i < 950 && !r.outputSelected(); ++i)
            {
                feed (false);
                ctl::waitBehindWorkerFor (r, {});
            }
            require (r.outputSelected() && Access::firstBlockArmed (r) && Access::heard (r) == count,
                     "control granted V but no audio block has used the permission");
            if (afterGrant == 1)
                require (Access::expireArmedFirstBlock (r), "simulate the first real callback crossing the deadline");
            else
                c.cancelVersionMediaReattach(); // Same path the editor uses on close.
            require (!feed (true, false) && Access::heard (r) == count,
                     "the first block returns unchanged dry A and does not count as hearing V");
            return;
        }
        bool sounding = false;
        for (int i = 0; i < (expired ? 100 : 1300); ++i)
        {
            sounding = feed (true);
            ctl::waitBehindWorkerFor (r, {});
            if (!expired && sounding) break;
            require (!sounding, "late output cannot bypass the expired restoration");
        }
        if (expired) return;
        require (sounding, "same Version resumes from an uncached position without pressing V");
        for (int i = 0; i < 4; ++i) require (feed (true), "continue the newly mapped gain");
        juce::AudioFormatManager formats; formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (expectedPath));
        std::vector<float> expected;
        require (reader && r.snapshot().appliedGainDb == gainDb
            && ref::readReferenceProbe (*reader, cursor - 256, 256, 48000, 2, expected), "same gain and independent Version PCM");
        const auto gain = std::pow (10.0, gainDb / 20.0);
        for (int f = 0; f < 256; ++f) for (int ch = 0; ch < 2; ++ch)
            require (std::abs (block.getSample (ch, f) - expected[static_cast<size_t> (2 * f + ch)] * gain) < 1.e-4,
                     "resume plays the selected passage at its previous gain");
    }, false, 16);
}

inline void vPrivateReattachDoesNotOwnBlockedIo (const juce::File& root)
{
    struct HookGuard { ~HookGuard() { rev::beforePrivateReattachOpenForTest.store (nullptr); } } hookGuard;
    privateProofEntered.reset();
    privateProofMayReturn.reset();
    privateProofExited.reset();
    rev::beforePrivateReattachOpenForTest.store (+[] {
        privateProofEntered.signal();
        privateProofMayReturn.wait (10000);
        privateProofExited.signal();
    });
    const auto started = Access::Clock::now();
    auto controllerOwner = std::async (std::launch::async, [&] {
        vNormalManifestReattach (root, false, false, false, false, 0, false, 2);
    });
    // Fixture creation (file preparation, alignment and a real V listen) is not
    // the teardown test. Keep the hook installed until the actual proof starts
    // or the fixture reports failure. The in-fixture proof deadline is unchanged.
    const auto entered = [&] {
        const auto deadline = started + std::chrono::seconds (90);
        do
        {
            if (privateProofEntered.wait (25)) return true;
            if (controllerOwner.wait_for (std::chrono::seconds (0)) == std::future_status::ready)
                return privateProofEntered.wait (0);
        } while (Access::Clock::now() < deadline);
        return false;
    }();
    const auto proofObserved = Access::Clock::now();
    const auto destroyed = entered && controllerOwner.wait_for (std::chrono::seconds (3)) == std::future_status::ready;
    privateProofMayReturn.signal();
    if (entered) privateProofExited.wait (2500);
    std::cout << "private copy proof reached: " << entered << ", fixture setup: "
              << std::chrono::duration_cast<std::chrono::milliseconds> (proofObserved - started).count()
              << " ms, controller destroyed while blocked: " << destroyed << std::endl;
    controllerOwner.get();
    require (destroyed, "actual controller teardown does not wait for the blocked reattach worker");
}

inline void vPrivateReattachFailureHasLifetime (const juce::File& root)
{
    struct Guard { ~Guard() { rev::beforePrivateReattachOpenForTest.store (nullptr); } } guard;
    rev::beforePrivateReattachOpenForTest.store (+[] { rev::threadOpenFailureForTest = true; });
    vNormalManifestReattach (root, false, false, false, false, 0, false, 3);
}

inline void vPrivateReattachRejectsStaleCopy (const juce::File& root)
{
    withVersion (root, false, [&] (auto&, R&, Device& d, auto&, auto&, int&, auto&)
    {
        auto& service = rev::service();
        const auto stamp = service.capturePrivateReattach(d.source);
        const std::atomic<bool> cancel {false};
        const auto proof = ref::RuntimeV2SourceRepository::preparePrivateReattachCopy(
            d.source, std::chrono::steady_clock::now()+std::chrono::seconds(3), cancel);
        require (proof.reason.isEmpty() && proof.snapshot && proof.snapshot->hasPrivateCopy(), "fresh proof exists");
        const auto adopted = service.publishPrivateReattach(d.source, proof, stamp);
        require (adopted != 0 && adopted != stamp && !service.publishPrivateReattach(d.source, proof, stamp),
                 "a successful proof is spent once and cannot replay");
        auto audio = juce::File(d.source.absolutePath);
        {
            juce::FileOutputStream output (audio);
            require (output.openedOk() && output.setPosition (0) && output.truncate().wasOk()
                     && output.writeText ("different underlying bytes", false, false, nullptr),
                     "replace only the fixture WAV");
            output.flush();
            require (output.getStatus().wasOk(), "flush the modified fixture");
        }
        service.advanceMonitorForTest(d.source, 4000);
        ctl::probeSourceNow(d.source);
        require (service.waitForCompletion(d.source,std::chrono::seconds(2))
            && service.privateReattachProof(d.source,adopted) != rev::Service::PrivateProof::current
            && !service.publishPrivateReattach(d.source,proof,stamp),
            "after real source verification rejects replacement, old proof cannot revive it");
    }, false, 16);
}
