// Included once by PluginProcessorLiveCompare.cpp. Non-RT operations stay on the message thread.
juce::String KirinHyphaProcessorBase::liveComparePreInstance() const
{
    const auto& selected = liveCompare.candidate.selectedPre;
    return selected.empty() ? pairedPreInstanceId() : juce::String (selected);
}

hypha::live_compare::StartResult KirinHyphaProcessorBase::startCandidateCompare (
    const juce::String& pre2, bool placementConfirmed, std::optional<std::uint64_t> pressedTicket)
{
    using namespace hypha::live_compare;
    const juce::ScopedLock lock (automaticPair.lock);
    const auto permission = pressedTicket.value_or (liveCompare.authority.ticket());
    if (role != Role::Post) return StartResult::notPost;
    if (! placementConfirmed || pre2.isEmpty()) return StartResult::notReady;
    if (candidateReturning()) return StartResult::returnPending;
    if (candidateMeasurementIsolated() || isRecording() || keepPhase() != KIRIN_KEEP_PHASE_IDLE)
        return StartResult::comparisonBusy;
    const auto pre1 = pairedPreInstanceId();
    if (pre1.isEmpty()) return StartResult::noPair;
    if (pre1 == pre2 || pre2 == instanceId()) return StartResult::notReady;
    const auto formatAtPress = liveCompare.formatGeneration.load (std::memory_order_acquire);
    double rateAtPress;
    {
        const juce::ScopedLock formatGuard (handleLock);
        rateAtPress = preparedFormat.sampleRate;
    }
    // Resolve both live identities before granting replacement; this does not prove placement.
    auto observer = std::make_unique<CandidateReturnObserver>();
    if (! observer->prepare (pairKeyForPreInstance (pre1.toStdString()),
                            static_cast<std::uint32_t> (rateAtPress)))
        return StartResult::preUnavailable;
    const auto& original = observer->source;
    if ((original.ring()->header.source.load (std::memory_order_acquire) & ringSourceMultiMono) != 0)
        return StartResult::preMultiMono;
    auto& state = liveCompare.candidate;
    state.selectedPre = pre2.toStdString(); state.originalPre = pre1.toStdString();
    const auto result = startLiveCompare (permission);
    if (result != StartResult::started) { state.selectedPre.clear(); state.originalPre.clear(); return result; }
    // startLiveCompare deliberately ends the old LISTEN; bind to the one it just published.
    const auto listen = liveCompare.listenSession.load (std::memory_order_acquire);
    const auto currentStart = [&] {
        return liveCompare.listenSession.load (std::memory_order_acquire) == listen
            && liveCompare.formatGeneration.load (std::memory_order_acquire) == formatAtPress
            && liveCompare.sessionActive.load (std::memory_order_acquire)
            && !state.returning.load (std::memory_order_acquire)
            && liveCompare.authority.ticket() == permission && liveCompare.authority.permitted();
    };
    auto mapping = liveCompare.ring.borrowControl();
    if (mapping == nullptr || mapping->ring() == nullptr)
    { mapping.reset(); stopLiveCompare(); state.selectedPre.clear(); state.originalPre.clear(); return StartResult::notReady; }
    observer->withdrawal = std::make_shared<SharedRingMapping>();
    if (!observer->withdrawal->open (mapping->key(), mapping->rate(), false)
        || observer->withdrawal->ring()->header.timing.ownerA.load() != mapping->ring()->header.timing.ownerA.load()
        || observer->withdrawal->ring()->header.timing.ownerB.load() != mapping->ring()->header.timing.ownerB.load())
    { mapping.reset(); stopLiveCompare(); state.selectedPre.clear(); state.originalPre.clear(); return StartResult::preUnavailable; }
    // Own the independent non-demand mapping from here; never wait for the format
    // lock while keeping the LISTEN publication's counted reader.
    const auto target = observer->withdrawal;
    mapping.reset();
    std::uint64_t scope = 0;
    bool admitted = false, admissionCurrent = false;
    {
        const juce::ScopedLock handleGuard (handleLock);
        admissionCurrent = currentStart();
        admitted = admissionCurrent && hyphaHandle && kirin_hypha_begin_local_blind (hyphaHandle, &scope);
    }
    if (! admitted)
    {
        stopLiveCompare(); state.selectedPre.clear(); state.originalPre.clear();
        return admissionCurrent ? StartResult::comparisonBusy : StartResult::notReady;
    }
    auto& transfer = target->ring()->header.candidate;
    const auto token = pairKeyForPreInstance (juce::Uuid().toString().toStdString()) | 1u;
    if (!currentStart())
    {
        releaseLocalBlindProductScope (scope);
        stopLiveCompare(); state.selectedPre.clear(); state.originalPre.clear();
        return StartResult::notReady;
    }
    const bool hadTail = state.tail.load (std::memory_order_acquire) != 0;
    if (hadTail) state.returnContext.fetch_add (1, std::memory_order_acq_rel);
    state.returnObserver.retire();
    if (!state.returnObserver.collect() || !state.returnObserver.publish (std::move (observer)))
    {
        releaseLocalBlindProductScope (scope);
        stopLiveCompare(); state.selectedPre.clear(); state.originalPre.clear(); return StartResult::notReady;
    }
    bool installed = false;
    bool stale = false;
    {
        const juce::ScopedLock handleGuard (handleLock);
        stale = !currentStart();
        if (!stale && state.tailHold.begin (hyphaHandle))
        {
            state.scope = scope; // existing project exclusion, reused by BLIND without declaring a trial
            state.isolated.store (true, std::memory_order_release);
            state.quietFrames.store (0, std::memory_order_release);
            state.token.store (token, std::memory_order_release);
            installed = true;
        }
    }
    const auto abandonBeforeTransfer = [&] (StartResult reason) {
        // This token was never admitted on PRE; only an earlier tail may still own the hold.
        // If the exact scope cannot be released, do not lose its owner: leave it to the normal drain.
        if (!releaseLocalBlindProductScope (scope) && installed)
        {
            stopLiveCompare();
            return reason;
        }
        {
            const juce::ScopedLock handleGuard (handleLock);
            if (installed)
            {
                state.scope = 0; state.token.store (0, std::memory_order_release);
                state.isolated.store (false, std::memory_order_release);
                state.returnSince.store (0, std::memory_order_release);
                state.returning.store (false, std::memory_order_release);
                if (!hadTail) state.tailHold.clear();
            }
        }
        state.returnObserver.retire(); state.returnObserver.collect();
        stopLiveCompare(); state.selectedPre.clear(); state.originalPre.clear();
        return reason;
    };
    if (!installed) return abandonBeforeTransfer (stale ? StartResult::notReady : StartResult::comparisonBusy);
   #ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
    if (afterCandidateTokenForTest) afterCandidateTokenForTest();
   #endif
    bool began = false;
    {
        const juce::ScopedLock handleGuard (handleLock);
        stale = !currentStart();
        if (!stale)
        {
            began = transfer.begin (token, original.key(), original.ring()->header.timing.ownerA.load(),
                                    original.ring()->header.timing.ownerB.load(), callbackWallNanos());
            stale = !currentStart();
            if (began && stale)
            {
                // begin resets released; withdraw this exact token again before allowing any return.
                transfer.released.store (token, std::memory_order_release);
                transfer.refreshLease (token, 0);
            }
        }
    }
    if (!began) return abandonBeforeTransfer (stale ? StartResult::notReady : StartResult::comparisonBusy);
    state.watchReturnProvenAt.store (0, std::memory_order_release);
    // A PRE may already have observed begin. Keep the normal drain/exclusion lifecycle in that case.
    state.tail.store (0, std::memory_order_release); state.tailPre.clear(); state.tailWithdrawal.reset();
    if (stale || !currentStart())
    {
        transfer.released.store (token, std::memory_order_release);
        transfer.refreshLease (token, 0);
        stopLiveCompare();
        return StartResult::notReady;
    }
    const auto track = state.trackHash.load (std::memory_order_acquire);
    const auto differs = [track] (const Ring& ring)
    {
        const auto other = ring.header.candidate.track.load (std::memory_order_acquire);
        return track != 0 && other != 0 && track != other;
    };
    state.trackMismatch = differs (*target->ring()) || differs (*original.ring());
    liveCompare.preparation.service (target->key(), target->rate(), liveCompare.authority.ticket());
    return StartResult::started;
}

void KirinHyphaProcessorBase::endCandidateCompare() noexcept
{
    auto& state = liveCompare.candidate;
    const auto token = state.token.load (std::memory_order_acquire);
    if (token == 0 || state.returning.exchange (true, std::memory_order_acq_rel)) return;
    state.returnSince.store (hypha::live_compare::callbackWallNanos(), std::memory_order_release);
    if (auto mapping = liveCompare.ring.borrowControl(); mapping != nullptr && mapping->ring() != nullptr)
    {
        auto& transfer = mapping->ring()->header.candidate;
        transfer.released.store (token, std::memory_order_release);
        transfer.refreshLease (token, 0);
    }
    state.quietFrames.store (0, std::memory_order_release);
}

void KirinHyphaProcessorBase::stopCandidateReceiver()
{
    auto& slot = liveCompare.candidate.receiver;
    if (!slot.withdraw()) return;
    if (role == Role::Pre)
        if (auto own = liveCompare.ring.borrowControl(); own && own->ring())
        {
            auto& transfer = own->ring()->header.candidate;
            if (auto* receiver = slot.control())
                transfer.acknowledgeReturn (receiver->token, receiver->lastOutput, receiver->lastGeneration);
            else if (!slot.hasStorage())
            {
                const auto token = transfer.owner.load (std::memory_order_acquire);
                if (token != 0 && !transfer.withdrawn (token))
                    transfer.acknowledgeReturn (token, {});
            }
        }
    slot.retire();
    slot.collect();
}

void KirinHyphaProcessorBase::serviceCandidateCompare()
{
    using namespace hypha::live_compare;
    auto& state = liveCompare.candidate;
    if (role == Role::Post)
    {
        state.returnObserver.collect();
        if (state.token.load() == 0)
        {
            const juce::ScopedLock handleGuard (handleLock);
            // The deadline's tail keeps the original upstream witness even if the selected pair changes.
            // A marker, or withdrawal plus the host bound, precedes the four-second count.
            if (state.tail.load() == 0) return;
            const auto rate = static_cast<std::uint32_t> (preparedFormat.sampleRate);
            const auto key = pairKeyForPreInstance (state.tailPre);
            const auto* observer = state.returnObserver.control();
            if (!observer || !observer->source.ring()->matches (key, rate))
            {
                auto replacement = std::make_unique<CandidateReturnObserver>();
                replacement->withdrawal = observer ? observer->withdrawal : state.tailWithdrawal;
                if (replacement->prepare (key, rate))
                {
                    if (!state.returnObserver.withdraw()) return;
                    state.returnContext.fetch_add (1, std::memory_order_acq_rel);
                    state.returnObserver.retire();
                    state.returnObserver.collect(); state.returnObserver.publish (std::move (replacement));
                }
            }
            const bool proven = state.quietContext.load (std::memory_order_acquire) == state.returnContext.load()
                && state.quietFrames.load() >= static_cast<std::uint64_t> (preparedFormat.sampleRate * 4.0);
            if (proven)
            {
                state.watchReturnFormatEpoch = liveCompare.formatGeneration.load (std::memory_order_acquire);
                state.watchReturnProvenAt.store (callbackWallNanos(), std::memory_order_release);
                state.tailHold.clear();
                state.tail.store (0, std::memory_order_release); state.tailPre.clear(); state.tailWithdrawal.reset();
                state.returnObserver.retire(); state.returnObserver.collect();
                state.returnContext.fetch_add (1, std::memory_order_acq_rel);
            }
            return;
        }
        if (state.originalPre != pairedPreInstanceId().toStdString() || ! liveCompare.authority.permitted()) endCandidateCompare();
        if (! state.returning.load())
        {
            const auto invalid = [&] {
                const auto mapping = liveCompare.ring.borrowControl();
                if (! mapping || ! mapping->ring()) return false;
                const auto& request = mapping->ring()->header.candidate;
                return request.owner.load() != state.token.load() || request.released.load() == state.token.load();
            }();
            if (invalid) stopLiveCompare (RecoveryReason::preUnavailable);
        }
        // Rebind only the drain observer after reprepare. Its new timing/marker starts empty;
        // the old PRE2 mapping remains solely as the withdrawn request's receipt.
        if (state.returning.load())
        {
            const auto rate = static_cast<std::uint32_t> (preparedFormat.sampleRate);
            const auto key = pairKeyForPreInstance (state.originalPre);
            const auto* observer = state.returnObserver.control();
            if (observer && !observer->source.ring()->matches (key, rate))
            {
                auto replacement = std::make_unique<CandidateReturnObserver>();
                replacement->withdrawal = observer->withdrawal;
                if (replacement->prepare (key, rate) && state.returnObserver.withdraw())
                {
                    // Withdrawal is final: a marker already passed stays passed when its PRE goes.
                    const bool passed = state.quietContext.load (std::memory_order_acquire) == state.returnContext.load()
                        && state.quietFrames.load() > 0;
                    if (! passed) state.returnContext.fetch_add (1, std::memory_order_acq_rel);
                    state.returnObserver.retire();
                    state.returnObserver.collect(); state.returnObserver.publish (std::move (replacement));
                }
            }
        }
        // Only a withdrawn, untouched request skips the downstream-history quarantine. Past the
        // overall deadline normal measurement resumes in a new window without that proof; the old
        // count is discarded and later comparisons prove their own clock and content as before.
        const auto since = state.returnSince.load (std::memory_order_acquire);
        const auto now = callbackWallNanos();
        const bool expired = since != 0 && now >= since && now - since >= CandidateProcessorState::returnLimitNanos;
        bool proven = false;
        {
            const juce::ScopedLock handleGuard (handleLock);
            const auto held = liveCompare.ring.borrowControl();
            proven = (held && held->ring() && held->ring()->header.candidate.returnedUntouched (state.token.load()))
                || (state.quietContext.load (std::memory_order_acquire) == state.returnContext.load()
                    && state.quietFrames.load() >= static_cast<std::uint64_t> (preparedFormat.sampleRate * 4.0));
        }
        if (state.returning.load() && (proven || expired))
        {
            if (!proven)
            {
                const juce::ScopedLock handleGuard (handleLock);
                if (! state.tailHold.begin (hyphaHandle)) return;
            }
            if (state.scope != 0 && ! releaseLocalBlindProductScope (state.scope)) return;
            if (liveCompare.blindScope == state.scope) liveCompare.blindScope = 0;
            state.scope = 0;
            const juce::ScopedLock handleGuard (handleLock);
            // Re-prepare may have invalidated the old-rate proof while the scope was released.
            const auto current = liveCompare.ring.borrowControl();
            const bool stillUntouched = current && current->ring()
                && current->ring()->header.candidate.returnedUntouched (state.token.load());
            const bool stillProven = stillUntouched || (state.quietContext.load (std::memory_order_acquire) == state.returnContext.load()
                && state.quietFrames.load() >= static_cast<std::uint64_t> (preparedFormat.sampleRate * 4.0));
            if (!stillProven && !expired) return;
            // Ended by the deadline alone: the tail stays out of PRE's alignment until it is proven.
            if (stillProven) { state.watchReturnFormatEpoch = liveCompare.formatGeneration.load (std::memory_order_acquire); state.watchReturnProvenAt.store (callbackWallNanos(), std::memory_order_release); state.tailHold.clear(); state.returnObserver.retire(); state.returnObserver.collect(); }
            else
            {
                state.tailPre = state.originalPre;
                if (const auto* kept = state.returnObserver.control()) state.tailWithdrawal = kept->withdrawal;
                state.tail.store (state.token.load(), std::memory_order_release);
            }
            state.returnContext.fetch_add (1, std::memory_order_acq_rel); // no count carries into a later return
            state.returnSince.store (0, std::memory_order_release);
            state.isolated.store (false, std::memory_order_release);
            state.token.store (0, std::memory_order_release);
            state.returning.store (false, std::memory_order_release);
            state.selectedPre.clear(); state.originalPre.clear(); state.trackMismatch = false;
        }
        return;
    }
    // A host may re-prepare on its own thread, under handleLock, while this timer runs. The
    // publication slot only excludes RT readers, so its non-RT owners share that one lock.
    const juce::ScopedTryLock ownership (handleLock);
    if (! ownership.isLocked()) return; // the prepare owns the receiver; the next tick continues
    auto own = liveCompare.ring.borrowControl();
    if (own == nullptr || own->ring() == nullptr) { stopCandidateReceiver(); return; }
    auto& transfer = own->ring()->header.candidate;
    transfer.track.store (state.trackHash.load(), std::memory_order_release);
    const auto token = transfer.owner.load (std::memory_order_acquire);
    const auto source = transfer.source.load (std::memory_order_acquire);
    auto* current = state.receiver.control();
   #ifdef KIRIN_HYPHA_TEST_WALL_CLOCK
    if (afterCandidateReceiverReadForTest) afterCandidateReceiverReadForTest();
   #endif
    // A restored PRE2 or a replaced PRE1 ends the old permission. A short clock/PCM gap does not.
    if (current != nullptr && current->token == token && (current->permission != liveCompare.authority.ticket()
        || ! current->source.ring()->matches (source, own->rate())))
    {
        transfer.released.store (token, std::memory_order_release);
        transfer.refreshLease (token, 0);
    }
    std::uint64_t leaseUntil = 0;
    const auto lease = transfer.readLease (token, callbackWallNanos(), leaseUntil);
    if (lease == CandidateTransfer::Lease::updating && current != nullptr && current->token == token
        && current->permission == liveCompare.authority.ticket()
        && current->source.key() == source && ! liveCompare.authority.restoring()
        && ! isRecording() && keepPhase() == KIRIN_KEEP_PHASE_IDLE
        && state.hostActive.load() && transfer.released.load() != token) return;
    const bool desired = transfer.released.load (std::memory_order_acquire) != token && lease == CandidateTransfer::Lease::valid && source != 0 && source != own->key()
        && state.hostActive.load() && ! liveCompare.authority.restoring() && ! isRecording() && keepPhase() == KIRIN_KEEP_PHASE_IDLE;
    if (current != nullptr && desired && current->token == token && current->source.key() == source
        && current->permission == liveCompare.authority.ticket() && current->source.ring()->matches (source, own->rate())
        && current->completion.command() == 0 && state.receiver.hasPublishedRealtime()) return;
    // A previous block's receipt cannot retire an in-flight first fade. Reuse LIVE's END
    // command/receipt and keep the receiver published until RT has completed that command.
    if (current != nullptr)
    {
        const bool completed = current->requestReturn() || !state.receiver.hasPublishedRealtime();
        const auto last = own->ring()->header.timing.wallNanos.load (std::memory_order_acquire);
        const auto now = callbackWallNanos();
        const bool inactive = !state.hostActive.load (std::memory_order_acquire)
            || (last != 0 && now > last && now - last > CandidateTransfer::leaseNanos);
        if (!completed && !inactive) return;
        // Withdrawal prevents a late callback from entering; existing readers must exit before
        // the final output position is read or a non-RT return receipt is published.
        if (!state.receiver.withdraw()) return;
        transfer.acknowledgeReturn (current->token, current->lastOutput, current->lastGeneration);
    }
    else if (!desired && !state.receiver.hasStorage())
    {
        const auto ended = token != 0 ? token : transfer.released.load (std::memory_order_acquire);
        TimingSnapshot last;
        if (ended != 0 && !transfer.withdrawn (ended))
        {
            readTiming (own->ring()->header.timing, last);
            transfer.acknowledgeReturn (ended, last.block, last.generation);
        }
    }
    state.receiver.retire();
    if (! state.receiver.collect()) return;
    if (! desired && transfer.released.load (std::memory_order_acquire) == token
        && ! transfer.replacing.load (std::memory_order_acquire))
    {
        auto expired = token;
        transfer.owner.compare_exchange_strong (expired, 0, std::memory_order_acq_rel);
    }
    if (! desired) return;
    auto receiver = std::make_unique<CandidateReceiver>();
    if (receiver->prepare (source, token, liveCompare.authority.ticket(), own->rate(), juce::jmax (getBlockSize(), 16384),
        transfer.sourceOwnerA.load(), transfer.sourceOwnerB.load()))
    {
        transfer.revokeReturn (token);
        state.receiver.publish (std::move (receiver));
    }
    else if (const auto* input = receiver->source.ring(); input != nullptr
        && (input->header.timing.ownerA.load() != transfer.sourceOwnerA.load()
            || input->header.timing.ownerB.load() != transfer.sourceOwnerB.load()))
    {
        // A different owner is conclusive even before the first receiver was prepared.
        // A missing mapping alone remains a transient wait, with the real input passing through.
        transfer.released.store (token, std::memory_order_release);
        transfer.refreshLease (token, 0);
    }
}

void KirinHyphaProcessorBase::processCandidateReceiver (hypha::live_compare::Ring& own,
    const hypha::live_compare::BlockClock& block, juce::AudioBuffer<float>& buffer, bool usable, bool offline) noexcept
{
    own.header.candidate.bypassed.store (bypassParam != nullptr && bypassParam->get(), std::memory_order_release);
    liveCompare.candidate.receiver.withRealtime ([&] (hypha::live_compare::CandidateReceiver& receiver)
    {
        const auto compensation = liveCompare.compensationState.load (std::memory_order_acquire);
        receiver.process (own, block, buffer.getArrayOfWritePointers(), buffer.getNumChannels(), usable,
            ! liveCompare.authority.restoring() && receiver.permission == liveCompare.authority.ticket(),
            (compensation & 1u) != 0, compensation, offline);
    });
}

bool KirinHyphaProcessorBase::candidateBypassed() const noexcept
{
    const auto mapping = liveCompare.ring.borrowControl();
    return candidateCompareActive() && mapping && mapping->ring()
        && mapping->ring()->header.candidate.bypassed.load (std::memory_order_acquire);
}

bool KirinHyphaProcessorBase::candidateHostInactive() const noexcept
{
    const auto mapping = liveCompare.ring.borrowControl();
    return candidateCompareActive() && mapping && mapping->ring()
        && mapping->ring()->header.candidate.hostInactive.load (std::memory_order_acquire);
}
