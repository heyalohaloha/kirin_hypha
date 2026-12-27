// Included inside v_direct_test.
struct ReaderExitDiagnostic
{
    int queue = -1, registration = -1, registrationError = 0;
    pid_t pid = 0;
    ~ReaderExitDiagnostic() { if (queue >= 0) ::close (queue); }
    void arm (const juce::File& helper)
    {
        pid = helper.getSiblingFile (helper.getFileName() + ".pid").loadFileAsString().getIntValue();
        if (pid <= 1) return;
        queue = ::kqueue();
        if (queue < 0) { registrationError = errno; return; }
        struct kevent watch {};
        EV_SET (&watch, static_cast<uintptr_t> (pid), EVFILT_PROC, EV_ADD | EV_ONESHOT, NOTE_EXIT, 0, nullptr);
        registration = ::kevent (queue, &watch, 1, nullptr, 0, nullptr);
        registrationError = registration < 0 ? errno : 0;
    }
    bool closedBeforeDeadline (pollfd& fifo, char& byte, int timeout, const char* leg) const
    {
        const auto deadline = Access::Clock::now() + std::chrono::milliseconds (timeout);
        struct kevent event {};
        int exitEvent = -1, eventError = 0;
        if (registration == 0)
        {
            do
            {
                const auto remaining = std::chrono::duration_cast<std::chrono::nanoseconds> (deadline - Access::Clock::now()).count();
                if (remaining <= 0) break;
                const timespec wait { static_cast<time_t> (remaining / 1000000000), static_cast<long> (remaining % 1000000000) };
                exitEvent = ::kevent (queue, nullptr, 0, &event, 1, &wait);
                eventError = exitEvent < 0 ? errno : 0;
            } while (exitEvent < 0 && eventError == EINTR);
        }
        const bool exited = exitEvent == 1 && (event.flags & EV_ERROR) == 0
            && event.ident == static_cast<uintptr_t> (pid) && (event.fflags & NOTE_EXIT) != 0;
        // FIFO close is not reliably POLLIN on macOS. Require actual expiry of
        // this process registration and EOF, both within the original deadline.
        const auto got = ::read (fifo.fd, &byte, 1);
        const auto readError = got < 0 ? errno : 0;
        const bool timely = Access::Clock::now() < deadline;
        std::fprintf (stderr, "reader-close leg=%s pid=%d reg=%d reg_errno=%d exit_event=%d event_errno=%d exit_confirmed=%d read=%zd read_errno=%d timely=%d\n",
            leg, int (pid), registration, registrationError, exitEvent, eventError, int (exited), got, readError, int (timely));
        return exited && got == 0 && timely;
    }
};

inline bool writePrivateReaderScript (const juce::File& script, const juce::String& text)
{
    if (script.exists()) return false;  // Only create a freshly owned fixture path.
    juce::FileOutputStream stream (script);
    if (!stream.openedOk() || !stream.writeText (text, false, false, "\n")) return false;
    stream.flush();
    return stream.getStatus().wasOk() && script.setExecutePermission (true);
}

inline void vDirectShutdownDuringRead (const juce::File& root)
{
    withVersion (root, true, [&] (auto&, R& r, auto&, auto&, auto&, int&, auto&)
    {
        const auto helper = root.getChildFile ("blocked-reader");
        const auto ready = root.getChildFile ("blocked-reader.ready");
        const auto stalled = root.getChildFile ("blocked-reader.stalled");
        require (::mkfifo (ready.getFullPathName().toRawUTF8(), 0600) == 0
            && ::mkfifo (stalled.getFullPathName().toRawUTF8(), 0600) == 0, "private fixture FIFOs");
        require (writePrivateReaderScript (helper, "#!/bin/sh\nexec 3>\"$0.ready\"\n"
            "/bin/dd bs=1 count=1 >/dev/null 2>/dev/null || exit 1\n"
            "printf '%s\\n' \"$$\" >\"$0.pid\"\nprintf x >&3\nexec /bin/cat \"$0.stalled\"\n"), "private blocking reader");
        const int watch = ::open (ready.getFullPathName().toRawUTF8(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        require (watch >= 0, "observe child lifetime");
        rev::DeviceIO::helperForTest.store (&helper);
        Access::claimUnpooled (r);
        pollfd lifetime {watch, POLLIN, 0};
        char byte;
        require (::poll (&lifetime, 1, 3000) == 1 && ::read (watch, &byte, 1) == 1,
                 "new reader received a storage request");
        ReaderExitDiagnostic diagnostic; diagnostic.arm (helper);
        rev::DeviceIO::helperForTest.store (nullptr);
        const auto& t = Access::ticket (r).value();
        const auto id = t.serial;
        require (Access::expire (r, id, t.deadline), "expire while the reader is held");
        const auto before = Access::Clock::now();
        require (Access::retire (r, id) == ref::AudioPages::Retirement::released
            && Access::Clock::now() - before < std::chrono::seconds (2),
            "the module worker joins without releasing storage");
        require (diagnostic.closedBeforeDeadline (lifetime, byte, 2000, "worker-cancel"),
                 "the blocked helper has closed its lifetime descriptor");
        ::close (watch);
    });

    const auto helper = root.getChildFile ("blocked-reader");
    const auto ready = root.getChildFile ("blocked-reader.ready");
    const int watch = ::open (ready.getFullPathName().toRawUTF8(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    require (watch >= 0, "observe the standby helper");
    pollfd lifetime {watch, POLLIN, 0};
    char byte;
    Access::Clock::time_point blocked;
    ReaderExitDiagnostic standbyExit;
    withVersion (root.getChildFile ("standby"), true, [&] (auto&, R& r, auto&, auto&, auto&, int& cursor, auto& feed)
    {
        staged (r, feed);
        auto& t = Access::ticket (r).value();
        ctl::servicePages (*t.standby, {}); // Finish prefetch at the staged position.
        cursor = 7 * 48000;
        require (!t.standby->readyAt (cursor, 256) && !feed (true, false), "seek needs new standby PCM");
        rev::DeviceIO::helperForTest.store (&helper);
        const auto until = Access::Clock::now() + std::chrono::seconds (2);
        do { Access::prepare (r); }
        while (::poll (&lifetime, 1, 10) == 0 && Access::Clock::now() < until);
        rev::DeviceIO::helperForTest.store (nullptr);
        require (::read (watch, &byte, 1) == 1, "only the staged seek refill reached blocked storage");
        standbyExit.arm (helper);
        blocked = Access::Clock::now();
    }); // Destroy the actual POST while the storage FIFO is still closed to writers.
    require (Access::Clock::now() - blocked < std::chrono::seconds (2), "POST destruction cancelled the refill");
    require (standbyExit.closedBeforeDeadline (lifetime, byte, 2000, "standby-shutdown"), "standby helper exited");
    ::close (watch);
}

inline void vDirectOldRefillCancelsOnShutdown (const juce::File& root, bool switchToNext = false)
{
    root.createDirectory();
    const auto helper = root.getChildFile ("old-refill-reader");
    const auto ready = root.getChildFile ("old-refill-reader.ready");
    const auto stalled = root.getChildFile ("old-refill-reader.stalled");
    require (::mkfifo (ready.getFullPathName().toRawUTF8(), 0600) == 0
        && ::mkfifo (stalled.getFullPathName().toRawUTF8(), 0600) == 0, "private old-reader FIFOs");
    require (writePrivateReaderScript (helper, "#!/bin/sh\nexec 3>\"$0.ready\"\n"
        "/bin/dd bs=1 count=1 >/dev/null 2>/dev/null || exit 1\n"
        "printf '%s\\n' \"$$\" >\"$0.pid\"\nprintf x >&3\nexec /bin/cat \"$0.stalled\"\n"), "fixture blocks only the old reader");
    const int watch = ::open (ready.getFullPathName().toRawUTF8(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    require (watch >= 0, "observe old-reader lifetime");
    struct Clean
    {
        int fd;
        ~Clean() { rev::DeviceIO::helperForTest.store (nullptr); ::close (fd); }
    } clean {watch};
    pollfd lifetime {watch, POLLIN, 0};
    char byte;
    Access::Clock::time_point before;
    ReaderExitDiagnostic oldExit;
    withVersion (root.getChildFile ("old-bank"), true, [&] (auto& c, R& r, Device& d, auto&, auto& output, int& cursor, auto& feed)
    {
        auto& old = ctl::currentPagesFor (r, {});
        cursor = 7 * 48000;
        require (!old.readyAt (cursor, 256), "the seek is uncached in the old bank");
        rev::DeviceIO::helperForTest.store (&helper);
        c.observeTransport (cursor, true, true); // request genuinely unread data
        require (Access::restartPageRefill (r), "keep the old refill thread running");
        require (::poll (&lifetime, 1, 2000) == 1 && ::read (watch, &byte, 1) == 1,
                 "the old background refill is blocked on storage");
        oldExit.arm (helper);
        rev::DeviceIO::helperForTest.store (nullptr);
        d.mount (true);
        // Finish the observation at the old, already-pinned passage; the
        // blocked seek still owns the old reader lock when we claim the swap.
        const auto reload = cursor - 256;
        juce::AudioBuffer<float> clockBlock (2, 256);
        c.observeTransport (reload, true, true);
        c.observeAInput (clockBlock, reload, true, true, true);
        if (switchToNext)
        {
            staged (r, feed);
            require (Access::awaitCommit (r), "new bank commits while old storage is still blocked");
            require (oldExit.closedBeforeDeadline (lifetime, byte, 1500, "old-refill-commit"),
                     "commit cancelled the displaced reader without deleting POST");
            const auto made = c.snapshot();
            const auto other = std::find_if (made.versions.begin(), made.versions.end(),
                [&] (const auto& v) { return v.id != made.selectedVersionId; });
            require (other != made.versions.end() && c.selectVersion (other->id), "choose a different Version");
            bool sounded = false;
            for (int i = 0; i < 1000 && !sounded; ++i)
            {
                sounded = feed (true) && r.outputSelected() && c.snapshot().switchingSlot == 0;
                ctl::waitBehindWorkerFor (r, {});
            }
            const auto binding = r.visualBinding();
            if (!sounded)
            {
                const auto state = c.snapshot();
                std::fprintf (stderr, "bounded-refill frame=%d ready=%d switching=%d roleState=%d page=%d reason=%s\n",
                    cursor, int (state.versionReady), state.switchingSlot, int (r.snapshot().state), int (r.snapshot().auditionPages),
                    state.pendingAudition.reasonCode.toRawUTF8());
            }
            require (sounded && binding.source && binding.source->absolutePath != d.source.absolutePath
                && c.snapshot().selectedVersionId == other->id, "another Version now plays");
            juce::AudioFormatManager formats; formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> source (formats.createReaderFor (juce::File (binding.source->absolutePath)));
            const auto position = ctl::mappedVersionPosition (r, cursor - 256, {});
            const auto gain = std::pow (10.0, r.snapshot().appliedGainDb / 20.0);
            std::vector<float> pcm;
            require (source && position >= 0
                && ref::readReferenceProbe (*source, static_cast<juce::int64> (std::round (position * source->sampleRate / 48000.0)),
                    256, 48000, 2, pcm), "independent third-reader PCM");
            for (int i = 0; i < 256; ++i) for (int ch = 0; ch < 2; ++ch)
                require (std::abs (output.getSample (ch, i) - pcm[2*i+ch] * gain) < 1.e-4, "new Version PCM after retirement");
            return;
        }
        Access::claim (r);
        require (Access::ticket (r) && old.normalReadSuspended (old.openGeneration()),
                 "the old direct bank is suspended while its refill is in flight");
        before = Access::Clock::now();
    }, false, switchToNext ? 14 : 8);
    if (switchToNext) return;
    require (Access::Clock::now() - before < std::chrono::seconds (2), "POST deletion did not wait for old storage");
    require (oldExit.closedBeforeDeadline (lifetime, byte, 2000, "old-refill-shutdown"),
             "old storage helper closed its lifetime descriptor");
}

inline void vDirectSlowNormalRead (const juce::File& root)
{
    withVersion (root, true, [&] (auto&, R& r, Device& d, auto&, auto&, int&, auto&)
    {
        const auto helper = root.getChildFile ("slow-normal-reader");
        const auto original = juce::String (KIRIN_REFERENCE_DEVICE_HELPER).replace ("'", "'\\''");
        require (writePrivateReaderScript (helper, "#!/bin/sh\n/bin/sleep 3.2\nexec '" + original + "' \"$@\"\n"), "slow helper delegates to the actual device protocol");
        struct Reset { ~Reset() { rev::DeviceIO::helperForTest.store (nullptr); } } reset;
        rev::DeviceIO::helperForTest.store (&helper);
        auto& bank = ctl::currentPagesFor (r, {});
        const auto serial = Access::serial (r);
        const auto generation = bank.openGeneration();
        constexpr int position = 7 * 48000;
        require (!bank.readyAt (position, 256), "normal direct V seeks to an unread region");
        bank.request (position);
        const auto begin = Access::Clock::now();
        ctl::servicePages (bank, {});
        require (Access::Clock::now() - begin >= std::chrono::milliseconds (3100)
            && &ctl::currentPagesFor (r, {}) == &bank && bank.openGeneration() == generation
            && Access::serial (r) == serial && !Access::ticket (r), "normal refill waits asynchronously without a swap");
        juce::AudioBuffer<float> decoded (2, 256);
        require (bank.renderResult (decoded, position, 1.0f) == ref::AudioPages::RenderResult::rendered,
                 "normal refill publishes PCM after the slow read");
        juce::AudioFormatManager formats; formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> decoder (formats.createReaderFor (juce::File (d.source.absolutePath)));
        std::vector<float> expected;
        require (decoder && ref::readReferenceProbe (*decoder, position, 256, 48000, 2, expected), "independent PCM");
        for (int i = 0; i < 256; ++i) for (int ch = 0; ch < 2; ++ch)
            require (std::abs (decoded.getSample (ch, i) - expected[2*i+ch]) < 1.e-4f, "exact slow-reader passage");
    }, false);
}

inline void vReattachCancelsBlockedReader (const juce::File& root)
{
    withVersion (root, true, [&] (auto& c, R& r, auto&, auto&, auto&, int&, auto& feed)
    {
        const auto helper = root.getChildFile ("reattach-reader");
        const auto ready = helper.getSiblingFile ("reattach-reader.ready");
        const auto stalled = helper.getSiblingFile ("reattach-reader.stalled");
        require (::mkfifo (ready.getFullPathName().toRawUTF8(), 0600) == 0
            && ::mkfifo (stalled.getFullPathName().toRawUTF8(), 0600) == 0, "private fixture FIFOs");
        require (writePrivateReaderScript (helper, "#!/bin/sh\nexec 3>\"$0.ready\"\n"
            "/bin/dd bs=1 count=1 >/dev/null 2>/dev/null || exit 1\n"
            "printf '%s\\n' \"$$\" >\"$0.pid\"\nprintf x >&3\nexec /bin/cat \"$0.stalled\"\n"), "private blocking reader");
        const int watch = ::open (ready.getFullPathName().toRawUTF8(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        require (watch >= 0, "observe this fixture helper");
        struct Reset
        {
            int fd;
            ~Reset() { rev::DeviceIO::helperForTest.store (nullptr); ::close (fd); }
        } reset {watch};
        const auto path = root.getChildFile ("version-switch/library/manifest.json");
        auto manifest = juce::JSON::parse (path);
        require (manifest.getDynamicObject() && manifest["versions"].getArray(), "read fixture Version manifest");
        const auto original = *manifest["versions"].getArray();
        auto changed = original;
        const auto active = r.snapshot().presetId;
        int index = -1;
        for (int n = 0; n < changed.size(); ++n)
            if (changed[n]["entry_id"].toString() == active) { index = n; break; }
        require (index >= 0, "withdraw chosen Version");
        changed.remove (index);
        const auto publish = [&] (const juce::Array<juce::var>& entries)
        {
            manifest.getDynamicObject()->setProperty ("versions", entries);
            manifest.getDynamicObject()->setProperty ("revision", int (manifest["revision"]) + 1);
            require (writeJson (path, manifest), "publish this fixture generation");
        };
        publish (changed);
        ctl::refreshOnlyFor (r, {});
        require (r.versionReattachWaiting() && Access::reportSyntheticMediaAbsent (r), "start media wait");
        publish (original);
        rev::DeviceIO::helperForTest.store (&helper);
        std::atomic<bool> done { false };
        auto control = std::async (std::launch::async, [&] {
            while (!done.load() && r.versionReattachWaiting())
            {
                ctl::refreshOnlyFor (r, {});
                ctl::waitSourceCheckFor (r, {});
            }
        });
        struct End
        {
            std::atomic<bool>& done;
            ~End() { done.store (true); }
        } end {done};
        pollfd lifetime {watch, POLLIN, 0};
        char byte;
        require (::poll (&lifetime, 1, 3500) == 1 && ::read (watch, &byte, 1) == 1,
                 "opening the reattached reader reaches bounded storage");
        ReaderExitDiagnostic diagnostic; diagnostic.arm (helper);
        const auto before = Access::Clock::now();
        c.cancelVersionMediaReattach();
        require (control.wait_for (std::chrono::seconds (2)) == std::future_status::ready
            && Access::Clock::now() - before < std::chrono::seconds (2),
            "cancel joins the reattachment without releasing its storage FIFO");
        require (diagnostic.closedBeforeDeadline (lifetime, byte, 2000, "reattach-window-cancel"),
                 "the blocked reattachment helper has exited");
        rev::DeviceIO::helperForTest.store (nullptr);
        for (int i = 0; i < 5; ++i) require (!feed (true), "no late reader success can resume V");
    }, false, 16);
}
