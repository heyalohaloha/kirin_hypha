namespace
{
using ReadStatus = hypha::analysis_presentation::Status;
ReadStatus presentationStatus (uint8_t raw) noexcept
{
    switch (raw)
    {
        case KIRIN_PRESENTATION_READY: return ReadStatus::ready;
        case KIRIN_PRESENTATION_BUSY: return ReadStatus::busy;
        case KIRIN_PRESENTATION_WRONG_SHAPE: return ReadStatus::wrongShape;
        default: return ReadStatus::missing;
    }
}
}

ReadStatus KirinHyphaProcessorBase::pollPsbTyped (KirinPsbView& out, KirinAbsoluteHandoff& timing) const
{
    if (role != Role::Post) return ReadStatus::missing;
    const juce::ScopedTryLock lock (handleLock);
    if (!lock.isLocked()) return ReadStatus::busy;
    if (!hyphaHandle || measurementFormatHeld()) return ReadStatus::missing;
    return presentationStatus (kirin_hypha_poll_run_typed (hyphaHandle, sizeof (out), nullptr, &out, &timing, false));
}

ReadStatus KirinHyphaProcessorBase::pollAbsoluteBatchTyped (KirinAbsoluteBatch& out, KirinAbsoluteHandoff& timing, uint64_t window) const
{
    if (role != Role::Post) return ReadStatus::missing;
    const juce::ScopedTryLock lock (handleLock);
    if (!lock.isLocked()) return ReadStatus::busy;
    if (!hyphaHandle || measurementFormatHeld()) return ReadStatus::missing;
    const bool share = window != 0 && watchWindows.selectedId() == window && canShareLiveAnalysisWatch();
    return presentationStatus (kirin_hypha_poll_run_typed (hyphaHandle, sizeof (out), &out, nullptr, &timing, share));
}

ReadStatus KirinHyphaProcessorBase::pollPerceptualBatchTyped (KirinPerceptualBatch& out) const
{
    if (role != Role::Post) return ReadStatus::missing;
    const juce::ScopedTryLock lock (handleLock);
    if (!lock.isLocked()) return ReadStatus::busy;
    if (!hyphaHandle || measurementFormatHeld()) return ReadStatus::missing;
    return presentationStatus (kirin_hypha_poll_perceptual_batch_typed (hyphaHandle, sizeof (out), &out));
}

ReadStatus KirinHyphaProcessorBase::pollSpectrumBatchTyped (KirinSpectrumBatch& out, uint64_t& post, uint64_t& delta, uint64_t window, bool share) const
{
    if (role != Role::Post) return ReadStatus::missing;
    const juce::ScopedTryLock lock (handleLock);
    if (!lock.isLocked()) return ReadStatus::busy;
    if (!hyphaHandle || measurementFormatHeld()) return ReadStatus::missing;
    const auto mode = window == 0 || watchWindows.selectedId() != window ? 0u
        : (share && canShareLiveAnalysisWatch() && ! hypha::live_compare::isAuCycle (analysisPairingLoopBlock()) ? 2u : 1u);
    return presentationStatus (kirin_hypha_poll_spectrum_batch_typed (hyphaHandle, sizeof (out), &out, &post, &delta, static_cast<uint8_t> (mode)));
}

ReadStatus KirinHyphaProcessorBase::pollMidSideSpectrumTyped (KirinMidSideSpectrumView& out, uint64_t& continuity, uint64_t window) const
{
    if (role != Role::Post) return ReadStatus::missing;
    const juce::ScopedTryLock lock (handleLock);
    if (!lock.isLocked()) return ReadStatus::busy;
    if (!hyphaHandle || measurementFormatHeld()) return ReadStatus::missing;
    const auto status = presentationStatus (kirin_hypha_poll_mid_side_spectrum_continuous_typed (hyphaHandle, sizeof (out), &out, &continuity));
    if (status == ReadStatus::ready && window != 0 && watchWindows.selectedId() == window)
        kirin_hypha_watch_spectrum_psb (hyphaHandle, nullptr, 0);
    return status;
}

hypha::analysis_presentation::Source KirinHyphaProcessorBase::analysisPresentationSource() const noexcept
{
    const auto authority = restoreOrPairTicket();
    const auto format = watchViewEngineGeneration();
    const auto engine = analysisApplication.presentationGeneration();
    const auto reset = analysisPresentationReset.load (std::memory_order_acquire);
    if (measurementFormatHeld() || !liveCompare.authority.sameSettledTicket (authority, restoreOrPairTicket())
        || format != watchViewEngineGeneration() || engine != analysisApplication.presentationGeneration()
        || reset != analysisPresentationReset.load (std::memory_order_acquire))
        return {};
    return {authority, format, engine, reset};
}

hypha::analysis_presentation::Status KirinHyphaProcessorBase::pollAnalysisSlotLabelTyped (juce::String& out) const
{
    using Status = hypha::analysis_presentation::Status;
    if (role != Role::Post) return Status::missing;
    const juce::ScopedTryLock lock (handleLock);
    if (!lock.isLocked()) return Status::busy;
    if (hyphaHandle == nullptr || measurementFormatHeld()) return Status::missing;
    KirinAnalysisOwners owners {};
    const auto status = kirin_hypha_poll_analysis_owners_typed (hyphaHandle, sizeof (owners), &owners);
    switch (status)
    {
        case KIRIN_PRESENTATION_READY:
            out = hypha::analysis_ui::slotOccupancyLabel (owners.occupied);
            return Status::ready;
        case KIRIN_PRESENTATION_BUSY: return Status::busy;
        case KIRIN_PRESENTATION_WRONG_SHAPE: return Status::wrongShape;
        default: return Status::missing;
    }
}

hypha::metric_needle::ReadStatus KirinHyphaProcessorBase::pollReferenceLiveMetrics (
    KirinReferenceLiveMetricFrame& output, std::uint64_t& pairRevision) const
{
    using Status = hypha::metric_needle::ReadStatus;
    const juce::ScopedTryLock lock (handleLock);
    pairRevision = liveCompare.authority.generation();
    if (! lock.isLocked()) return Status::busy;
    if (hyphaHandle == nullptr
        || ! kirin_hypha_poll_reference_live_metrics (hyphaHandle, &output)
        || output.version != KIRIN_REFERENCE_LIVE_METRIC_ABI_VERSION
        || output.struct_size != sizeof (output))
        return Status::missing;
    return Status::ready;
}

// Deferred: PRE own SHARP exceeded the CPU acceptance budget. These inert entry
// points preserve shell compatibility without acquiring a lease or touching native IO.
void KirinHyphaProcessorBase::setPreSharpObservationEnabled (bool enabled)
{
    juce::ignoreUnused (enabled);
}
bool KirinHyphaProcessorBase::pollPreSharp (KirinPreSharpFrame& output) const
{
    juce::ignoreUnused (output);
    return false;
}
