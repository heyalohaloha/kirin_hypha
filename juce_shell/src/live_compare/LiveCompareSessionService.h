// Included by PluginProcessorLiveCompare.cpp: Message-thread restore and session servicing.
// Message thread. A session belongs to the PRE ring it opened: a changed or cleared pair, or a PRE
// that closed that ring (re-prepared, removed), ends it. Returns true when it ended the session.
bool KirinHyphaProcessorBase::serviceLiveCompare()
{
    serviceCandidateCompare();
    // Only the message thread changes stages or retires a ring. RT permission was already
    // revoked by the host restore fence, even if this service has not run yet.
    const auto restore = liveCompare.authority.generation();
    const bool restored = role == Role::Post && restore != liveCompare.restoreServiced;
    liveCompare.restoreServiced = restore;
    if (restored)
    {
        ++liveCompare.blindPreparation;
        forgetBlindTrial();
        stopLiveCompare (restore == liveCompare.pairRevocationGeneration.load (std::memory_order_acquire)
            ? hypha::live_compare::RecoveryReason::pairChanged
            : hypha::live_compare::RecoveryReason::restored); // holds POST and explicit END
    }
    // INV-LC14: half a second without a callback means nothing sounds (the DAW stopped), so END's
    // return finishes now; the first block after the quiet rises at once.
    if (role == Role::Post && liveCompare.completion.pending() && hypha::live_compare::quietSince (
            liveCompare.lastCallbackNanos.load (std::memory_order_acquire), hypha::live_compare::callbackWallNanos()))
        if (hypha::live_compare::GainUpdate update (liveCompare.gainRevision); update)
        {
            liveCompare.postTarget.store (1.0f, std::memory_order_release);
            liveCompare.postActual.store (1.0f, std::memory_order_release);
            liveCompare.preAudible.store (false, std::memory_order_release); // nothing to fade: a new LISTEN starts now
            liveCompare.preWaiting.store (false, std::memory_order_release);
            liveCompare.quietReturn.fetch_add (1, std::memory_order_acq_rel);
            liveCompare.completion.complete (liveCompare.completion.command());
        }
    if (role == Role::Post && liveCompare.completion.receipt() > liveCompare.finishServiced)
    {
        liveCompare.finishServiced = liveCompare.completion.receipt();
        stopLiveCompare();
        liveCompare.blindStage = hypha::live_compare::BlindStage::idle;
        liveCompare.selection.select (false);
        liveCompare.blind.reset();
        forgetBlindTrial();
        liveCompare.blindPreparationReason = hypha::live_compare::RecoveryReason::none;
    }
    const bool inactive = ! liveCompare.sessionActive.load (std::memory_order_acquire);
    // PRE owns its publication for the prepared format, independently of POST session/fade state.
    // This retirement manages only POST's reader and renderer lease.
    if (role == Role::Post && inactive && ! candidateMeasurementIsolated() && ! liveCompare.completion.pending()
        && ! liveCompare.preAudible.load (std::memory_order_acquire))
    {
        liveCompare.ring.retire();
        collectWithin (liveCompare.ring);
    }
    if (liveCompare.blindScope != 0 && inactive
        && ! liveCompare.completion.pending()
        && ! liveCompare.preAudible.load (std::memory_order_acquire)
        && ! candidateMeasurementIsolated() && releaseLocalBlindProductScope (liveCompare.blindScope))
        liveCompare.blindScope = 0;
    if (role != Role::Post || ! liveCompare.sessionActive.load (std::memory_order_acquire))
    {
        if (role == Role::Post)
        {
            const auto pre = writesEnabled.load (std::memory_order_acquire) && liveCompareSupported()
                ? liveComparePreInstance() : juce::String();
            liveCompare.preparation.service (pre.isNotEmpty()
                ? hypha::live_compare::runtimePairKey (pre.toStdString(), runtimePairProcessId) : 0,
                static_cast<std::uint32_t> (preparedFormat.sampleRate), liveCompare.authority.ticket());
            serviceW5Selection();
        }
        return restored;
    }
    const auto pre = liveComparePreInstance();
    auto mapping = liveCompare.ring.borrowControl();
    const bool current = mapping != nullptr && mapping->ring() != nullptr && pre.isNotEmpty()
        && hypha::live_compare::runtimePairKey (pre.toStdString(), runtimePairProcessId) == mapping->key()
        && mapping->ring()->header.ownerClosed.load (std::memory_order_acquire) == 0;
    if (current)
        return false;
    const bool pairChanged = mapping != nullptr && (pre.isEmpty()
        || hypha::live_compare::runtimePairKey (pre.toStdString(), runtimePairProcessId) != mapping->key());
    mapping.reset();
    stopLiveCompare (pairChanged ? hypha::live_compare::RecoveryReason::pairChanged
                                : hypha::live_compare::RecoveryReason::preUnavailable);
    return true;
}
