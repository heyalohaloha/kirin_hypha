// Included inside v_direct_test.

// A host that idles its callbacks without reporting a stop: the press lands while the last
// playing report is still fresh, the heartbeat lapses, and audio resumes before the service timer.
inline void vBlindPressBeforeCallbackLapse (const juce::File& root)
{
    withVersion (root, true, [] (auto& c, R& r, Device&, const auto& dry, auto& block, int& cursor, auto& feed)
    {
        for (int n = 0; n < 14; ++n) require (feed (true, false), "lapse: settled normal V plays");
        c.setEditorPresented (true);
        require (c.selectVisualSlot (1), "lapse: the Version page owns the press");
        const auto id = c.requestBlind (blindPress (c.snapshot()), false, true);
        require (id != 0 && !c.startView().trial.valid(), "lapse: the fresh press is one numbered wait");
        c.servicePendingAudition (-22, -6, true);
        require (c.startView().id == id && !c.startView().trial.valid(),
                 "lapse: a block observed before the press cannot start the trial");
        c.servicePendingAudition (-22, -6, false);
        require (c.startView().id == id && !c.startView().trial.valid(),
                 "lapse: the request survives the lost heartbeat");
        const int resumedAt = cursor;
        const bool sounded = feed (true, false);
        bool dryA = !sounded;
        for (int ch = 0; ch < 2 && dryA; ++ch)
            for (int f = 0; f < 256 && dryA; ++f)
                dryA = block.getSample (ch, f) == dry.getSample (ch, resumedAt + f);
        require (dryA, "lapse: the first resumed block is A on every sample, not the V from before the press");
        for (int n = 0; n < 1200 && !c.startView().trial.valid(); ++n)
        {
            feed (true);
            ctl::waitBehindWorkerFor (r, {});
        }
        const auto trial = c.startView();
        require (trial.id == id && trial.phase == ref::ReferenceStartIntent::Phase::running && trial.trial.valid(),
                 "lapse: resumed playback starts the original request");
        for (int n = 0; n < 4; ++n) feed (true);
        require (c.startView().id == id && c.startView().trial.sequence == trial.trial.sequence
                 && Access::blindSession (r).sequence == trial.trial.sequence,
                 "lapse: further service keeps the one trial");
        require (c.endBlindRequest (id), "lapse: the trial keeps its numbered END");
    }, false);
}

// The BLIND press waits for the next playing block. V is refused in between, which the comparison meets, and allowed
// again: no trial begins, V is not heard either, and a new press starts one.
inline void vBlindWaitEndsWithRefusal (const juce::File& root)
{
    withVersion (root, true, [] (auto& c, R& r, Device&, const auto& dry, auto& block, int& cursor, auto& feed)
    {
        for (int n = 0; n < 14; ++n) require (feed (true, false), "refused wait: settled normal V plays");
        c.setEditorPresented (true);
        require (c.selectVisualSlot (1), "refused wait: the Version page owns the press");
        const auto id = c.requestBlind (blindPress (c.snapshot()), false, true);
        require (id != 0 && ! c.startView().trial.valid(), "refused wait: the press is one numbered wait");
        const auto song = r.visualBinding().source;
        require (song != nullptr, "refused wait: V is published");
        const auto authority = rev::service().watch (*song);
        authority->confirmUnavailable (ref::sourceReadBlocked);
        c.serviceRefusals();
        authority->unavailable.store (0, std::memory_order_release);
        require (c.snapshot().pendingAudition.reasonCode == ref::sourceReadInterrupted, "refused wait: and the reason is said");
        for (int n = 0; n < 60; ++n)
        {
            const int from = cursor;
            require (! feed (true), "refused wait: V is not heard again");
            for (int ch = 0; ch < 2; ++ch) for (int f = 0; f < 256; ++f)
                require (juce::exactlyEqual (block.getSample (ch, f), dry.getSample (ch, from + f)), "refused wait: every sample is A");
            require (! c.startView().trial.valid(), "refused wait: no trial begins for the old press");
            ctl::waitBehindWorkerFor (r, {});
        }
        require (c.startView().id != id, "refused wait: the old press is over");
        const auto again = c.requestBlind (blindPress (c.snapshot()), false, true);
        require (again != 0 && again != id, "refused wait: a new press is accepted");
        for (int n = 0; n < 1200 && ! c.startView().trial.valid(); ++n) { feed (true); ctl::waitBehindWorkerFor (r, {}); }
        require (c.startView().id == again && c.startView().trial.valid(), "refused wait: and starts its trial");
        for (int n = 0; n < 8; ++n) feed (true);
        // Refused while the trial runs, and allowed again: the trial is over, and neither side comes back by itself.
        authority->confirmUnavailable (ref::sourceReadBlocked);
        feed (true); c.serviceRefusals();
        authority->unavailable.store (0, std::memory_order_release);
        for (int n = 0; n < 60; ++n)
        {
            const int from = cursor;
            require (! feed (true), "refused trial: V is not heard again");
            for (int ch = 0; ch < 2; ++ch) for (int f = 0; f < 256; ++f)
                require (juce::exactlyEqual (block.getSample (ch, f), dry.getSample (ch, from + f)), "refused trial: every sample is A");
            ctl::waitBehindWorkerFor (r, {});
        }
        require (! r.outputSelected() && ! r.hasHeldSelection(), "refused trial: nothing is kept for later");
        require (c.endBlindRequest (again), "refused wait: which has its own END");
    }, false);
}

template<class Exercise>
void withLapsedBlindWait (const juce::File& root, Exercise exercise)
{
    withVersion (root, true, [&] (auto& c, R& r, Device&, const auto& dry, auto& block, int& cursor, auto& feed)
    {
        std::uint32_t clock = 1000;
        for (int n = 0; n < 14; ++n)
        {
            c.setBlindReceiptClockForTest (clock += 5);
            require (feed (true, false), "audio first: settled normal V plays");
        }
        bool differs = false;
        for (int ch = 0; ch < 2 && !differs; ++ch)
            for (int f = 0; f < 256 && !differs; ++f)
                differs = block.getSample (ch, f) != dry.getSample (ch, cursor - 256 + f);
        require (differs, "audio first: the fixture V is not the A PCM");
        c.setEditorPresented (true);
        require (c.selectVisualSlot (1), "audio first: the Version page owns the press");
        const auto id = c.requestBlind (blindPress (c.snapshot()), false, true);
        require (id != 0 && !c.startView().trial.valid(), "audio first: the fresh press is one numbered wait");
        c.servicePendingAudition (-22, -6, true);
        require (c.startView().id == id && !c.startView().trial.valid(),
                 "audio first: a block observed before the press cannot start the trial");
        // More than the 400 ms heartbeat window passes with no callback and no service.
        c.setBlindReceiptClockForTest (clock += 401);
        exercise (c, r, dry, block, cursor, feed, clock, id);
        c.setBlindReceiptClockForTest (0);
    }, false);
}

// Drive the callback without the fixture's RT probe when injecting a non-RT service inside it.
template<class C, class Dry, class Block>
bool renderGapBlock (C& c, const Dry& dry, Block& block, int& cursor)
{
    for (int ch = 0; ch < 2; ++ch) block.copyFrom (ch, 0, dry, ch, cursor, 256);
    c.observeTransport (cursor, true, true);
    c.observeAInput (block, cursor, true, true, true);
    const bool sounded = c.renderSelectedB (block, cursor, true, true, true);
    cursor += 256;
    if (!sounded)
        for (int ch = 0; ch < 2; ++ch)
            require (std::memcmp (block.getReadPointer (ch), dry.getReadPointer (ch, cursor - 256),
                                  256 * sizeof (float)) == 0, "every resumed A sample is unchanged");
    return sounded;
}

inline void vBlindPressDuringGapReservationRead (const juce::File& root)
{
    withVersion (root, true, [] (auto& c, R&, Device&, const auto& dry, auto& block, int& cursor, auto& feed)
    {
        std::uint32_t clock = 1000;
        for (int n = 0; n < 14; ++n)
        {
            c.setBlindReceiptClockForTest (clock += 5);
            require (feed (true, false), "gap race: settled normal V plays");
        }
        c.setEditorPresented (true);
        require (c.selectVisualSlot (1), "gap race: the Version page owns the press");
        const auto press = blindPress (c.snapshot());
        int calls = 0;
        ref::ReferenceStartIntent::Id id = 0;
        c.setAfterInheritedWaitReadForTest ([&] {
            ++calls;
            c.setBlindReceiptClockForTest (clock + 399);
            id = c.requestBlind (press, false, true);
            c.setBlindReceiptClockForTest (clock + 401);
        });
        c.setBlindReceiptClockForTest (clock + 401);
        const bool firstV = renderGapBlock (c, dry, block, cursor);
        c.setAfterInheritedWaitReadForTest ({});
        c.setBlindReceiptClockForTest (clock + 406);
        const bool secondV = renderGapBlock (c, dry, block, cursor);
        require (calls == 1 && id != 0, "gap race: the reservation published after the callback read");
        require (!firstV && !secondV, "gap race: neither resumed block may emit the previously playing V");
    }, false);
}

inline void vBlindAudioResumesBeforeLapseService (const juce::File& root, bool serviceInside = false)
{
    withLapsedBlindWait (root, [serviceInside] (auto& c, R& r, const auto& dry, auto& block, int& cursor,
                                                 auto& feed, auto& clock, auto id)
    {
        int services = 0;
        if (serviceInside)
            c.setAfterPlayingArrivalForTest ([&] { ++services; c.servicePendingAudition (-22, -6, true); });
        const bool sounded = serviceInside ? renderGapBlock (c, dry, block, cursor) : feed (true, false);
        c.setAfterPlayingArrivalForTest ({});
        require (services == (serviceInside ? 1 : 0) && !sounded, "the resumed block emits only A");
        require (c.startView().id == id && !c.startView().trial.valid(),
                 "audio first: the request survives the lapse the audio thread saw");
        for (int n = 0; n < 1200 && !c.startView().trial.valid(); ++n)
        {
            c.setBlindReceiptClockForTest (clock += 5);
            feed (true);
            ctl::waitBehindWorkerFor (r, {});
        }
        const auto trial = c.startView();
        require (trial.id == id && trial.phase == ref::ReferenceStartIntent::Phase::running && trial.trial.valid(),
                 "audio first: resumed playback starts the original request");
        for (int n = 0; n < 4; ++n) { c.setBlindReceiptClockForTest (clock += 5); feed (true); }
        require (c.startView().id == id && c.startView().trial.sequence == trial.trial.sequence
                 && Access::blindSession (r).sequence == trial.trial.sequence,
                 "audio first: further service keeps the one trial");
        require (c.endBlindRequest (id), "audio first: the trial keeps its numbered END");
    });
}

inline void vBlindProvisionalStartMustNotLeakVersionAfterGap (const juce::File& root)
{
    withVersion (root, true, [] (auto& c, R& r, Device&, const auto& dry, auto& block, int& cursor, auto& feed)
    {
        std::uint32_t clock = 1000;
        for (int n = 0; n < 14; ++n)
        {
            c.setBlindReceiptClockForTest (clock += 5);
            require (feed (true, false), "commit gap: settled normal V plays");
        }
        c.setEditorPresented (true);
        require (c.selectVisualSlot (1), "commit gap: select Version");
        const auto id = c.requestBlind (blindPress (c.snapshot()), false, true);
        require (id != 0, "commit gap: numbered request");
        int injected = 0;
        c.setBeforeBlindOutputForTest ([&] {
            ++injected;
            c.setBlindReceiptClockForTest (clock += 401);
            require (!renderGapBlock (c, dry, block, cursor),
                     "commit gap: before owner output, the resumed block must be original A");
        });
        for (int n = 0; n < 1200 && injected == 0; ++n)
        {
            c.setBlindReceiptClockForTest (clock += 5);
            feed (true);
            ctl::waitBehindWorkerFor (r, {});
        }
        c.setBeforeBlindOutputForTest ({});
        require (injected == 1, "commit gap: reached the output boundary once");
    }, false);
}

enum class BlindCloseOrder { duringCancel, afterBlock, beforeLapse };

inline void vBlindCloseOnResume (const juce::File& root, BlindCloseOrder order)
{
    withLapsedBlindWait (root, [order] (auto& c, R& r, const auto& dry, auto& block, int& cursor,
                                         auto& feed, auto&, auto id)
    {
        const auto close = [&] {
            c.setEditorPresented (false);
            c.cancelVersionMediaReattach();
            require (!c.endBlindRequest (id), "window close already retired this exact ID");
        };
        int callbacks = 0;
        const auto resume = [&] {
            ++callbacks;
            return renderGapBlock (c, dry, block, cursor);
        };
        if (order == BlindCloseOrder::beforeLapse)
        {
            int closes = 0;
            c.setBeforeInheritedLapseForTest ([&] { ++closes; close(); });
            require (resume() && closes == 1, "close won: stale audio CAS leaves normal V sounding");
            c.setBeforeInheritedLapseForTest ({});
            require (feed (true) && r.outputSelected(), "close won: ordinary V stays selected");
        }
        else
        {
            if (order == BlindCloseOrder::duringCancel)
                c.setBeforeInheritedCancelForTest ([&] { require (!resume(), "lapse won inside window close"); });
            else
                require (!resume(), "first resumed block was A before close");
            close();
            c.setBeforeInheritedCancelForTest ({});
            require (!feed (true, false), "the very next block is dry before service");
            c.servicePendingAudition (-22, -6, true);
            require (!feed (true) && !c.auditionHeld() && !r.hasHeldSelection() && !r.outputSelected()
                     && c.pendingSlot() == 0, "service cannot resurrect the released V");
        }
        require (callbacks == 1 && c.startView().id == 0 && !Access::blindActive (r),
                 "closed wait owns neither a request nor a trial");
    });
}

// The final mapped block reaches the end of a whole-song Version and the host then idles
// without a stop report or another block.
inline void vBlindSongEndInsideBlock (const juce::File& root, int framesBeforeEnd)
{
    withVersion (root, true, [framesBeforeEnd] (auto& c, R& r, Device&, const auto& dry, auto&, int& cursor, auto& feed)
    {
        require (c.startBlind (-22, -6), "song end: start a whole-song trial");
        feed (true, false);
        require (c.selectBlindStimulus (1), "song end: listen to stimulus one");
        for (int i = 0; i < 3; ++i) feed (true, false);
        const auto before = Access::blindFacts (r);
        require (before.stimulusOneAudibleFrames > 0, "song end: the trial has in-song credit");
        const int resumeAt = cursor;
        auto& pages = ctl::currentPagesFor (r, {});
        const auto length = pages.lengthInSamples();
        const auto at = length - framesBeforeEnd;
        require (at > resumeAt && at + 256 >= length && at < length
                 && at <= dry.getNumSamples() - framesBeforeEnd, "song end: the block starts inside the song");
        pages.request (at);
        ctl::servicePages (pages, {});
        juce::AudioBuffer<float> last (2, 256);
        last.clear();
        for (int ch = 0; ch < 2; ++ch) last.copyFrom (ch, 0, dry, ch, static_cast<int> (at), framesBeforeEnd);
        c.observeTransport (at, true, true);
        c.observeAInput (last, at, true, true, true);
        require (c.renderSelectedB (last, at, true, true, true), "song end: the trial renders its final block");
        const auto atEnd = Access::blindFacts (r);
        require (atEnd.trialId == before.trialId
                 && atEnd.stimulusOneAudibleFrames - before.stimulusOneAudibleFrames
                        <= static_cast<std::uint64_t> (framesBeforeEnd)
                 && atEnd.stimulusTwoAudibleFrames == before.stimulusTwoAudibleFrames,
                 "song end: only in-song samples can count as heard");
        auto& worker = Access::ordinaryWorker (r);
        require (!worker.isThreadRunning(), "song end: the fixture controls ordinary worker startup");
        ref::resetReferenceTestCaptureTurns (&r);
        require (worker.startThread (juce::Thread::Priority::normal), "song end: start the ordinary Version worker");
        const auto reached = ref::waitForReferenceTestCaptureTurns (&r, 56);
        require (worker.stopThread (3000), "song end: join the ordinary worker before inspecting the trial");
        ref::resetReferenceTestCaptureTurns (nullptr);
        require (reached, "song end: the worker passed the ordinary expiry without audio callbacks");
        const auto held = Access::blindFacts (r);
        require (Access::blindActive (r) && held.trialId == before.trialId
                 && held.assignmentCommitmentSha256 == before.assignmentCommitmentSha256
                 && held.stimulusOneAudibleFrames == atEnd.stimulusOneAudibleFrames
                 && held.stimulusTwoAudibleFrames == atEnd.stimulusTwoAudibleFrames,
                 "song end: the callback gap keeps the same trial, assignment and in-song credit");
        cursor = resumeAt;
        feed (true, false);
        Access::poll (r);
        feed (true, false);
        require (c.selectBlindStimulus (2), "song end: choose the other label after returning inside");
        for (int i = 0; i < 4; ++i) feed (true, false);
        const auto after = Access::blindFacts (r);
        require (Access::blindActive (r) && after.trialId == before.trialId
                 && after.assignmentCommitmentSha256 == before.assignmentCommitmentSha256
                 && after.stimulusOneAudibleFrames >= atEnd.stimulusOneAudibleFrames
                 && after.stimulusTwoAudibleFrames > 0,
                 "song end: the same trial records listening after the return");
    }, false);
}
