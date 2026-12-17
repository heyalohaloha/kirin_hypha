#include "PluginProcessor.h"
#include "HyphaAnalysisUiText.h"
#include "HyphaAnalysisFfiAdapter.h"

// Local curves belong to the measurement engine. Watch requests and in-flight
// polls still use the stricter per-prepare stamp, including block-size changes.
std::uint64_t KirinHyphaProcessorBase::analysisDisplayGeneration() const
{
    const juce::ScopedLock lock (handleLock);
    return hyphaHandle != nullptr && ! measurementFormatHeld() ? analysisApplication.generation() : 0;
}

void KirinHyphaProcessorBase::normalizeSpectrumSelectionForInputChannels (int channels) noexcept
{
    if (role != Role::Post || channels == 2)
        return;
    if (channels > 2)
    {
        analysisDemandOwner.replaceCurrentRequest ({});
        analysisApplication.requestChanged();
        return;
    }
    const auto displayed = preferredSpectrumDisplaySelection.load (std::memory_order_acquire);
    const bool stereoSelection = displayed == KIRIN_SPECTRUM_CHANNEL_SIDE
                              || displayed == KIRIN_SPECTRUM_SELECTION_MID_SIDE;
    if (stereoSelection || preferredSpectrumChannelMode.load (std::memory_order_acquire)
                              == KIRIN_SPECTRUM_CHANNEL_SIDE)
        preferredSpectrumChannelMode.store (KIRIN_SPECTRUM_CHANNEL_LR, std::memory_order_release);
    if (stereoSelection)
        preferredSpectrumDisplaySelection.store (KIRIN_SPECTRUM_CHANNEL_LR, std::memory_order_release);

    auto demand = requestedAnalysisDemand();
    if (demand.kind == hypha::analysis::Kind::midSideSpectrum)
    {
        demand.kind = hypha::analysis::Kind::spectrum;
        demand.channelMode = preferredSpectrumChannelMode.load (std::memory_order_acquire);
        analysisDemandOwner.replaceCurrentRequest (demand);
        analysisApplication.requestChanged();
    }
    else if (hypha::analysis::usesChannelMode (demand.kind)
             && (demand.channelMode == KIRIN_SPECTRUM_CHANNEL_SIDE
                 || (stereoSelection && demand.kind == hypha::analysis::Kind::spectrum)))
    {
        demand.channelMode = KIRIN_SPECTRUM_CHANNEL_LR;
        analysisDemandOwner.replaceCurrentRequest (demand);
        analysisApplication.requestChanged();
    }
}

std::uint64_t KirinHyphaProcessorBase::beginAnalysisUiSession() noexcept
{
    if (role != Role::Post)
        return 0;
    const juce::ScopedLock sl (handleLock);
    const auto owner = analysisDemandOwner.begin();
    analysisApplication.requestChanged();
    if (hyphaHandle != nullptr && writesEnabled.load (std::memory_order_acquire))
        serviceRequestedAnalysisUnderHandleLock();
    return owner;
}

bool KirinHyphaProcessorBase::serviceRequestedAnalysisUnderHandleLock()
{
    if (hyphaHandle == nullptr || ! writesEnabled.load (std::memory_order_acquire))
        return false;
    const auto demand = requestedAnalysisDemand();
    if (! analysisApplication.shouldApply (demand))
        return analysisApplication.isApplied (demand);

    hypha::analysis::ShippingFfiAdapter adapter { hyphaHandle };
    const auto previous = analysisApplication.previousForCurrentEngine();
    const bool accepted = hypha::analysis::apply (previous, demand, adapter);

    if (accepted)
    {
        analysisApplication.applicationSucceeded (demand);
        // The band DRUM chose rides with ATTACK onto this engine, whether new or re-enabled.
        if (hypha::analysis::isAttack (demand))
            kirin_hypha_set_attack_band (hyphaHandle,
                                         preferredAttackBand.load (std::memory_order_acquire));
    }
    else
    {
        // Failure must never become an applied-state claim. Both stop calls are idempotent and
        // leave the existing Rust Coordinator as the sole owner of process-wide slot admission.
        kirin_hypha_set_spectrum_visible (hyphaHandle, false);
        kirin_hypha_set_attack_enabled (hyphaHandle, false);
        analysisApplication.applicationFailed();
    }
    return accepted;
}

bool KirinHyphaProcessorBase::setAnalysisDemand (
    std::uint64_t owner, hypha::analysis::Demand demand)
{
    if (role != Role::Post || owner == 0
        || ! analysisDemandOwner.isCurrent (owner)
        || ! hypha::analysis::valid (demand)
        || (hypha::analysis::isAttack (demand)
            && ! hypha::meter_context::drumAttackAvailable (meterContextPreference()))
        || ((demand.kind == hypha::analysis::Kind::midSideSpectrum
             || demand.channelMode == KIRIN_SPECTRUM_CHANNEL_SIDE)
            && getTotalNumInputChannels() != 2))
        return false;

    const juce::ScopedLock sl (handleLock);
    if (! stereoWorkflowsSupported())
        return false;
    const auto changed = analysisDemandOwner.requested() != demand;
    if (! analysisDemandOwner.set (owner, demand))
        return false;
    if (changed)
        analysisApplication.requestChanged();
    // The request is accepted even while a new handle is preparing. Its one authoritative
    // application point runs after enable, and visible-editor service retries bounded failures.
    serviceRequestedAnalysisUnderHandleLock();
    return true;
}

void KirinHyphaProcessorBase::releaseAnalysisDemand (std::uint64_t owner)
{
    if (role != Role::Post || owner == 0
        || ! analysisDemandOwner.isCurrent (owner))
        return;
    const juce::ScopedLock sl (handleLock);
    const auto changed = hypha::analysis::active (analysisDemandOwner.requested());
    if (! analysisDemandOwner.clear (owner))
        return;
    if (changed)
        analysisApplication.requestChanged();
    serviceRequestedAnalysisUnderHandleLock();
}

void KirinHyphaProcessorBase::endAnalysisUiSession (std::uint64_t owner)
{
    if (role != Role::Post || owner == 0)
        return;
    const juce::ScopedLock sl (handleLock);
    if (! analysisDemandOwner.isCurrent (owner))
        return;
    analysisDemandOwner.end (owner);
    analysisApplication.requestChanged();
    serviceRequestedAnalysisUnderHandleLock();
}

bool KirinHyphaProcessorBase::pollAttackBatch (KirinAttackBatch& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr
        && kirin_hypha_poll_attack_batch (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollAttackEvents (KirinAttackEventBatch& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr
        && kirin_hypha_poll_attack_events (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollAttackWaveform (KirinAttackWaveformBatch& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr
        && kirin_hypha_poll_attack_waveform (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollAttackDetails (KirinAttackDetailBatch& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr
        && kirin_hypha_poll_attack_details (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollAttackPreWaveform (KirinAttackWaveformBatch& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr
        && kirin_hypha_poll_attack_pre_waveform (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollAttackPreDetails (KirinAttackDetailBatch& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr
        && kirin_hypha_poll_attack_pre_details (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollAttackPairEvents (KirinAttackPairEventBatch& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr
        && kirin_hypha_poll_attack_pair_events (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::setAttackBand (uint8_t band)
{
    if (role != Role::Post || band > 8)
        return false;
    preferredAttackBand.store (band, std::memory_order_release);
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr && writesEnabled.load (std::memory_order_acquire)
        && kirin_hypha_set_attack_band (hyphaHandle, band);
}

bool KirinHyphaProcessorBase::pollAttackBand (KirinAttackBandBatch& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr
        && kirin_hypha_poll_attack_band (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollAttackBandSummary (KirinAttackBandSummary& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr && kirin_hypha_poll_attack_band_summary (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollAttackBandEnvelope (std::int64_t eventSample,
                                                      KirinAttackBandHitEnvelope& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr
        && kirin_hypha_poll_attack_band_envelope (hyphaHandle, eventSample, &out);
}

bool KirinHyphaProcessorBase::attackStats (KirinAttackStats& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr
        && kirin_hypha_attack_stats (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollPsb (KirinPsbView& out) const
{
    const juce::ScopedLock sl (handleLock);
    return role == Role::Post && hyphaHandle != nullptr && kirin_hypha_poll_psb (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::canShareLiveAnalysisWatch() const noexcept
{
    const auto channels = getTotalNumInputChannels();
    return role == Role::Post && (channels == 1 || channels == 2) && heartbeatLive()
        && hostTransportReport() == HostTransportReport::playing && ! liveCompare.authority.restoring()
        && ! candidateMeasurementIsolated() && (bypassParam == nullptr || ! bypassParam->get())
        && ! isNonRealtime() && ! isHostRecording() && ! formatChangeHeld.load (std::memory_order_acquire);
}

void KirinHyphaProcessorBase::stageWatchPsb (uint64_t window, const KirinPsbView* shown, bool busyWhileShown,
                                            uint64_t authority, uint64_t format) const
{
    if (role != Role::Post || window == 0 || watchWindows.selectedId() != window) return;
    const juce::ScopedTryLock sl (handleLock);
    if (! sl.isLocked() || hyphaHandle == nullptr || watchWindows.selectedId() != window
        || format == 0 || format != watchViewEngineGeneration() || authority != restoreOrPairTicket()) return;
    const bool eligible = canShareLiveAnalysisWatch()
        && analysisPairingLoopBlock() != hypha::live_compare::LoopPairingBlock::auCycle;
    if (! eligible || ! busyWhileShown)
        kirin_hypha_watch_spectrum_psb (hyphaHandle, eligible ? shown : nullptr,
                                      eligible && shown != nullptr ? sizeof (*shown) : 0);
}

bool KirinHyphaProcessorBase::setSpectrumChannelMode (uint8_t channelMode)
{
    if (role != Role::Post || channelMode > KIRIN_SPECTRUM_CHANNEL_SIDE)
        return false;
    if (channelMode == KIRIN_SPECTRUM_CHANNEL_SIDE
        && getTotalNumInputChannels() != 2)
        return false;
    preferredSpectrumChannelMode.store (channelMode, std::memory_order_release);
    return true;
}

bool KirinHyphaProcessorBase::spectrumLowScope() const noexcept
{
    return preferredSpectrumLowScope.load (std::memory_order_acquire);
}

void KirinHyphaProcessorBase::setSpectrumLowScope (bool low) noexcept
{
    preferredSpectrumLowScope.store (low, std::memory_order_release);
}

bool KirinHyphaProcessorBase::setSpectrumDisplaySelection (
    uint8_t selection, bool absoluteTarget)
{
    if (role != Role::Post || selection > KIRIN_SPECTRUM_SELECTION_MID_SIDE)
        return false;
    const bool midSide = selection == KIRIN_SPECTRUM_SELECTION_MID_SIDE;
    const bool stereoOnly = selection == KIRIN_SPECTRUM_CHANNEL_SIDE || midSide;
    if ((stereoOnly && getTotalNumInputChannels() != 2)
        || (midSide && ! absoluteTarget))
        return false;
    if (! midSide)
        preferredSpectrumChannelMode.store (selection, std::memory_order_release);
    preferredSpectrumDisplaySelection.store (selection, std::memory_order_release);
    return true;
}

void KirinHyphaProcessorBase::stageSpectrumWatchMarks (uint64_t window, const KirinWatchSpectrumMarksV1* payload,
    const KirinWatchSpectrumLowPeaksV1* peaks, uint64_t authority, uint64_t format) noexcept
{
    if (role != Role::Post || window == 0) return;
    const juce::ScopedTryLock lock (handleLock);
    if (! lock.isLocked() || hyphaHandle == nullptr || watchWindows.selectedId() != window
        || format == 0 || format != watchViewEngineGeneration() || authority != restoreOrPairTicket()) return;
    const bool active = canShareLiveAnalysisWatch();
    kirin_hypha_watch_spectrum_marks (hyphaHandle, active ? payload : nullptr, active && payload != nullptr ? sizeof (*payload) : 0);
    kirin_hypha_watch_spectrum_low_peaks (hyphaHandle, active ? peaks : nullptr, active && peaks != nullptr ? sizeof (*peaks) : 0);
}

bool KirinHyphaProcessorBase::pollSpectrum (KirinSpectrumView& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr && kirin_hypha_poll_spectrum (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollSpectrumBatch (KirinSpectrumBatch& out, uint64_t* postContinuity, uint64_t* deltaContinuity, uint64_t watchWindow, bool canShare) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr) return false;
    uint64_t ignoredPost = 0, ignoredDelta = 0;
    auto* post = postContinuity != nullptr ? postContinuity : &ignoredPost;
    auto* delta = deltaContinuity != nullptr ? deltaContinuity : &ignoredDelta;
    if (watchWindow == 0 || watchWindows.selectedId() != watchWindow)
        return kirin_hypha_poll_spectrum_batch_continuous (hyphaHandle, &out, post, delta);
    return kirin_hypha_poll_spectrum_batch_watch (hyphaHandle, &out, post, delta,
        canShare && canShareLiveAnalysisWatch()
            && analysisPairingLoopBlock() != hypha::live_compare::LoopPairingBlock::auCycle);
}

bool KirinHyphaProcessorBase::pollMidSideSpectrum (KirinMidSideSpectrumView& out, uint64_t* continuity, uint64_t watchWindow) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    uint64_t ignored = 0;
    if (hyphaHandle != nullptr && watchWindow != 0 && watchWindows.selectedId() == watchWindow)
        kirin_hypha_watch_spectrum_psb (hyphaHandle, nullptr, 0);
    return hyphaHandle != nullptr
        && kirin_hypha_poll_mid_side_spectrum_continuous (hyphaHandle, &out,
                                                       continuity != nullptr ? continuity : &ignored);
}

void KirinHyphaProcessorBase::stageWatchSharp (uint64_t window, const KirinPerceptualView* pair,
    const KirinAbsoluteView* absolute, const KirinWatchSharpNeedleV1* needle, bool needleMode,
    uint64_t authority, uint64_t format) noexcept
{
    if (role != Role::Post || ! window || watchWindows.selectedId() != window) return;
    const juce::ScopedTryLock lock (handleLock);
    if (! lock.isLocked() || hyphaHandle == nullptr || watchWindows.selectedId() != window
        || format == 0 || format != watchViewEngineGeneration() || authority != restoreOrPairTicket()) return;
    const bool active = canShareLiveAnalysisWatch();
    const bool pairOk = active && ! analysisPairingLoopBlocked();
    kirin_hypha_watch_time_sharp (hyphaHandle, pairOk ? pair : nullptr,
        active ? absolute : nullptr, active ? needle : nullptr, needleMode);
}

bool KirinHyphaProcessorBase::pollPerceptual (KirinPerceptualView& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr && kirin_hypha_poll_perceptual (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollPerceptualBatch (KirinPerceptualBatch& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr && kirin_hypha_poll_perceptual_batch (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollAbsoluteBatch (KirinAbsoluteBatch& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr && kirin_hypha_poll_absolute_batch (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollAnalysisSlotLabel (juce::String& out) const
{
    if (role != Role::Post)
        return false;
    static_assert (sizeof (KirinAnalysisOwners) == 528u, "Analysis owner ABI must match Rust");
    KirinAnalysisOwners owners {};
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr || ! kirin_hypha_poll_analysis_owners (hyphaHandle, &owners))
        return false;
    // File-lock observations, not the number of available names, determine fullness.
    out = hypha::analysis_ui::slotOccupancyLabel (owners.occupied);
    return true;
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
