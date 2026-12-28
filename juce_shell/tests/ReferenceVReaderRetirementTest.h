// Included inside v_direct_test. Recovery uses the production non-RT service.
template<class ConfirmTicket>
void requireOneRetirementThroughService (R& r, ref::AudioPages& retired, std::uint64_t open,
    std::uint64_t serial, Access::Clock::time_point deadline, ConfirmTicket confirmTicket)
{
    using Result = ref::AudioPages::Retirement;
    auto* const active = &ctl::currentPagesFor (r, {});
    const auto activeOpen = active->openGeneration();
    const auto output = r.outputSelected();
    const auto unchanged = [&]
    {
        return &ctl::currentPagesFor (r, {}) == active && active->openGeneration() == activeOpen
            && r.outputSelected() == output;
    };
    require (active != &retired && Access::ticket (r) && retired.openGeneration() == open,
             "only the inactive generation can be retired");
    while (const auto& ticket = Access::ticket (r))
    {
        require (Access::Clock::now() < deadline, "retirement completes within its real observation deadline");
        require (ticket->serial == serial && confirmTicket() && retired.openGeneration() == open && unchanged(),
                 "while waiting, the same ticket owns the same inactive generation and output is unchanged");
        Access::poll (r);
        require (unchanged(), "a production service tick cannot change the current generation or output");
        if (Access::ticket (r)) std::this_thread::yield();
    }
    require (Access::Clock::now() < deadline && retired.openGeneration() == open + 1,
             "the inactive generation advances exactly once within the deadline");
    require (Access::retire (r, serial) == Result::stale && retired.openGeneration() == open + 1 && unchanged(),
             "a duplicate retirement of the finished ticket is stale");
    // The released bank wakes its own refill thread, which may hold the reader lock for a
    // moment. That duplicate answers busy and changes nothing; only stale ends the check.
    auto duplicate = retired.tryRetireVersion (open);
    unsigned busy = 0;
    for (; duplicate == Result::busy && Access::Clock::now() < deadline; ++busy)
    {
        require (retired.openGeneration() == open + 1 && unchanged(), "a busy duplicate retirement changes nothing");
        std::this_thread::yield();
        duplicate = retired.tryRetireVersion (open);
    }
    if (busy != 0) std::fprintf (stderr, "duplicate-retirement busy_answers=%u\n", busy);
    require (duplicate == Result::stale && retired.openGeneration() == open + 1 && unchanged(),
             "duplicate retirement is stale and cannot change either generation or output");
}

// The live test observes only atomic bank generations and normal audio output
// while the worker owns the swap. Inspect the ticket again only after joining it.
template<class Feed, class Release>
void requireRetirementOnOrdinaryWorker (R& r, ref::AudioPages& retired, std::uint64_t open,
    std::uint64_t serial, const Device& device, juce::AudioBuffer<float>& block, int& cursor,
    const Feed& feed, const Release& release, const char* scenario)
{
    using Result = ref::AudioPages::Retirement;
    auto* const active = &ctl::currentPagesFor (r, {});
    const auto activeOpen = active->openGeneration();
    const auto output = r.outputSelected();
    const auto gain = std::pow (10.0, r.snapshot().appliedGainDb / 20.0);
    require (active != &retired && Access::ticket (r) && Access::ticket (r)->serial == serial
        && retired.openGeneration() == open, "the original inactive generation is still held");

    // Independently decode the fixture before starting the time measurement.
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    std::vector<float> expected;
    if (output)
    {
        std::unique_ptr<juce::AudioFormatReader> decoder (formats.createReaderFor (juce::File (device.source.absolutePath)));
        require (decoder && decoder->sampleRate == 48000.0 && ref::readReferenceProbe (*decoder, 0,
            decoder->lengthInSamples, 48000, 2, expected), "independent 48 kHz Version PCM");
    }
    auto& worker = Access::ordinaryWorker (r);
    require (!worker.isThreadRunning(), "fixture worker must be stopped before the measured handoff");
    ctl::stagedLaunchFor (r, {}) = std::launch::async;
    std::mutex mutex;
    std::condition_variable cadence;
    std::unique_lock<std::mutex> lock (mutex);
    unsigned blocks = 0;
    const auto verifyBlock = [&]
    {
        const auto hostPosition = cursor;
        const auto position = output ? ctl::mappedVersionPosition (r, hostPosition, {}) : 0;
        require (&ctl::currentPagesFor (r, {}) == active && active->openGeneration() == activeOpen
            && r.outputSelected() == output, "retirement cannot change current bank, generation or output");
        // feed() compares bit-exact dry A itself when renderSelectedB returns false.
        require (feed (true, false) == output, "each callback retains its selected output through retirement");
        if (output)
        {
            require (position >= 0 && (position + 256) * 2 <= static_cast<std::int64_t> (expected.size()),
                     "every Version sample has an independent in-range PCM reference");
            for (int sample = 0; sample < 256; ++sample) for (int channel = 0; channel < 2; ++channel)
                require (std::abs (block.getSample (channel, sample)
                    - expected[static_cast<size_t> (2 * (position + sample) + channel)] * gain) < 1.e-4,
                    "each Version block retains the same PCM and gain");
        }
        ++blocks;
    };
    // An actual block while the old ownership is held, then real-duration audio
    // callbacks while the production thread runs its normal non-RT service.
    verifyBlock();
    require (retired.openGeneration() == open, "a held generation does not retire during the audio block");
    const auto begin = Access::Clock::now(), deadline = begin + std::chrono::seconds (3);
    require (worker.startThread (juce::Thread::Priority::normal), "start the ordinary Version worker");
    release();
    do
    {
        verifyBlock();
        const auto generation = retired.openGeneration();
        require (generation == open || generation == open + 1, "only one retirement may advance the generation");
        if (generation == open + 1) break;
        const auto next = begin + std::chrono::nanoseconds (static_cast<long long> (blocks - 1) * 256000000000LL / 48000);
        cadence.wait_until (lock, std::min (deadline, next), [] { return false; });
    } while (Access::Clock::now() < deadline);
    const auto elapsed = Access::Clock::now() - begin;
    require (worker.stopThread (3000), "join the production worker before inspecting its ticket");
    const auto micros = std::chrono::duration_cast<std::chrono::microseconds> (elapsed).count();
    std::fprintf (stderr, "retirement-worker scenario=%s blocks=%u elapsed_us=%lld output=%c\n",
        scenario, blocks, static_cast<long long> (micros), output ? 'V' : 'A');
    require (elapsed < std::chrono::seconds (3) && blocks >= 2 && retired.openGeneration() == open + 1
        && !Access::ticket (r), "ordinary worker retires exactly once within the original three seconds");
    require (Access::retire (r, serial) == Result::stale && retired.tryRetireVersion (open) == Result::stale
        && retired.openGeneration() == open + 1 && &ctl::currentPagesFor (r, {}) == active
        && active->openGeneration() == activeOpen && r.outputSelected() == output,
        "duplicate retirement is stale, with unchanged current generation and output");
}

inline juce::WaitableEvent copied, releaseCopy;
inline void vDirectSwapRetiresOnlyTheOwnedGeneration (const juce::File& root)
{
    using Result = ref::AudioPages::Retirement;
    withVersion (root.getChildFile ("decoder"), true, [] (auto&, R& r, Device& d, auto&, auto& block, int& cursor, auto& feed)
    {
        juce::WaitableEvent entered, done;
        auto reader = std::async (std::launch::async, [&] { Access::holdReader (r, entered, done); });
        require (entered.wait (30000), "old reader locked before preparation");
        staged (r, feed);
        const auto id = Access::ticket (r)->serial;
        auto* const bank = Access::ticket (r)->oldBank;
        const auto open = bank->openGeneration();
        require (Access::awaitCommit (r) && feed (true, false), "D2 plays while D1 is held");
        const auto* active = &ctl::currentPagesFor (r, {});
        const auto activeOpen = active->openGeneration();
        const auto output = r.outputSelected();
        require (Access::retire (r, id) == Result::busy && bank->openGeneration() == open
            && &ctl::currentPagesFor (r, {}) == active && active->openGeneration() == activeOpen
            && r.outputSelected() == output, "D2 plays while only D1 retirement is blocked");
        requireRetirementOnOrdinaryWorker (r, *bank, open, id, d, block, cursor, feed,
            [&] { done.signal(); reader.get(); }, "decoder-held");
    });
    for (bool cancel : {false, true})
        withVersion (root.getChildFile (juce::String (int (cancel))), true,
            [=] (auto& c, R& r, Device& d, auto&, auto& block, int& cursor, auto& feed)
        {
            staged (r, feed);
            const auto& t = *Access::ticket (r);
            auto* bank = cancel ? t.standby : t.oldBank;
            const auto id = t.serial, open = bank->openGeneration();
            const auto pos = t.plan.position.start;
            ref::AudioPages::setRenderCopyHookForTest (+[] (ref::AudioPages&) { copied.signal(); releaseCopy.wait (5000); });
            auto reader = std::async (std::launch::async, [=]
            {
                juce::AudioBuffer<float> block (2, 256);
                return bank->renderResult (block, pos, 1);
            });
            require (copied.wait (30000), "reader owns actual cells");
            if (cancel)
            {
                c.selectA();
                require (!feed (true, false), "settle the ordinary A selection before observing retirement");
            }
            else require (Access::awaitCommit (r) && feed (true, false), "publish and hear V before retiring old reader");
            const auto* active = &ctl::currentPagesFor (r, {});
            const auto activeOpen = active->openGeneration();
            const auto output = r.outputSelected();
            require (Access::retire (r, id) == Result::busy && bank->openGeneration() == open
                && &ctl::currentPagesFor (r, {}) == active && active->openGeneration() == activeOpen
                && r.outputSelected() == output, "no release or output change on busy");
            requireRetirementOnOrdinaryWorker (r, *bank, open, id, d, block, cursor, feed,
                [&] { releaseCopy.signal(); reader.get(); }, cancel ? "copy-cancelled" : "copy-committed");
        });
}
inline void vDirectSwapExpiresOnceToA (const juce::File& root)
{
    withVersion (root.getChildFile ("busy"), true, [] (auto&, R& r, auto&, auto&, auto&, int&, auto&)
    {
        juce::WaitableEvent entered, done;
        auto reader = std::async (std::launch::async, [&] { Access::holdReader (r, entered, done); });
        require (entered.wait (30000), "old decoder holds its read lock");
        Access::poll (r);
        const auto& t = Access::ticket (r).value();
        require (Access::expire (r, t.serial, t.deadline) && !r.outputSelected()
            && !Access::expire (r, t.serial, t.deadline)
            && reader.wait_for (std::chrono::seconds (0)) == std::future_status::timeout,
            "one expiry without old reader cooperation");
        done.signal(); reader.get();
    });
    for (int choice : {0, 1, 2, 3})
        withVersion (root.getChildFile (juce::String (choice)), true,
            [=] (auto& c, R& r, Device& d, auto&, auto&, int& cursor, auto& feed)
        {
            staged (r, feed);
            const auto& t = *Access::ticket (r);
            const auto limit = t.deadline;
            require (!Access::expire (r, t.serial, limit - Access::Clock::duration (1)), "deadline exclusive before boundary");
            if (choice == 1) c.selectA();
            if (choice == 2)
            {
                require (c.selectVisualSlot (1), "open the Version page before pressing BLIND");
                require (c.startBlind (-22, -6), "BLIND precedes expiry");
            }
            if (choice == 3)
            {
                juce::File file (d.source.absolutePath);
                sourceHashMutationTarget = &file;
                mutateSourceDuringHash();
                sourceHashMutationTarget = nullptr;
                ctl::probeSourceNow (d.source, 4000);
                require (!rev::service().readVerifiedDevice (d.source)
                    && t.probe.identity.next.authority->unavailable.load() == 2, "one changed byte has no proof");
            }
            require (Access::expire (r, t.serial, choice == 3 ? limit - std::chrono::milliseconds (1) : limit)
                     == (choice == 0 || choice == 3), "only the owning normal V expires");
            require (!Access::expire (r, t.serial, limit) && !Access::commit (r) && !r.outputSelected()
                && Access::blindActive (r) == (choice == 2)
                && &ctl::currentPagesFor (r, {}) == t.oldBank, "late success cannot restart or revoke BLIND");
            if (choice == 0)
            {
                auto* const old = t.oldBank;
                auto* const standby = t.standby;
                const auto oldOpen = old->openGeneration(), standbyOpen = standby->openGeneration();
                const auto serial = t.serial;
                const auto expired = decltype (t.decision)::expired;
                const auto sameExpiredTicket = [&]
                {
                    const auto& current = Access::ticket (r);
                    return current && current->serial == serial && current->decision == expired
                        && !r.outputSelected();
                };
                // The boundary above is injected; bound subsequent asynchronous cleanup by real monotonic time.
                const auto recoveryDeadline = Access::Clock::now() + std::chrono::seconds (2);
                require (sameExpiredTicket() && !feed (true, false)
                    && &ctl::currentPagesFor (r, {}) == old && old->openGeneration() == oldOpen,
                    "at expiry the block is dry A and only the same expired ticket remains");
                requireOneRetirementThroughService (r, *standby, standbyOpen, serial, recoveryDeadline, sameExpiredTicket);
                cursor = 7 * 48000;
                require (!feed (true, false), "after retirement recovery still renders dry A");
                ctl::refreshOnlyFor (r, {});
                Access::poll (r);
                require (!Access::ticket (r) && !r.outputSelected() && !Access::commit (r)
                    && &ctl::currentPagesFor (r, {}) == old && old->openGeneration() == oldOpen
                    && standby->openGeneration() == standbyOpen + 1, "late success cannot reopen the expired Version");
                c.observeTransport (cursor, true, false);
                require (c.requestAudition (1, -22, -6), "one explicit V press");
                for (double now : {10.0, 20.0})
                {
                    c.servicePendingAudition (-22, -6, true, now);
                    const auto view = c.snapshot().pendingAudition;
                    require (view.stage == ref::PendingAuditionView::Stage::play && view.reasonCode.isEmpty(),
                             "stopped playback does not start the page timer");
                    Access::poll (r);
                    require (!Access::ticket (r), "no swap at a stopped position");
                }
                feed (true, false);
                Access::poll (r);
                feed (true, false);
                const auto end = Access::Clock::now() + std::chrono::seconds (2);
                do { Access::poll (r); c.servicePendingAudition (-22, -6, true); std::this_thread::yield(); }
                while (!r.outputSelected() && Access::Clock::now() < end);
                require (r.outputSelected() && &ctl::currentPagesFor (r, {}) != old && feed (true, false),
                         "the new press starts the replacement reader");
            }
        });
}
