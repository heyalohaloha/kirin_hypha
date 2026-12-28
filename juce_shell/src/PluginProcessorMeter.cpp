#include "PluginProcessor.h"
#include "kirin_hypha_vu_calibration_ffi.h"
#include "HyphaWatchReferenceState.h"
#include "kirin_hypha_display_ffi.h"
#include "kirin_hypha_record_binding_ffi.h"
#include <algorithm>
#include <chrono>
#include <cmath>

bool KirinHyphaProcessorBase::pollWatchDisplay (KirinWatchDisplay& out) const
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr)
        return false;
    return kirin_hypha_poll_meter_display (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollRecordDisplay (KirinRecordDisplay& out) const
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr)
        return false;
    return kirin_hypha_poll_record_display (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollRecordWavBindingWaiting (bool& waiting) const
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr) { waiting = false; return true; }
    const auto status = kirin_hypha_record_wav_binding_status (hyphaHandle);
    if (status < 0) return false;
    waiting = status == 1;
    return true;
}

bool KirinHyphaProcessorBase::pollMeterSession (KirinMeterSession& out) const
{
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr && kirin_hypha_poll_meter_session (hyphaHandle, &out);
}

void KirinHyphaProcessorBase::stageWatchTimePair (uint64_t window, bool eligible, const KirinObservatoryFrame* level) noexcept
{
    if (role != Role::Post || ! window || watchWindows.selectedId() != window) return;
    const juce::ScopedTryLock lock (handleLock);
    if (! lock.isLocked() || hyphaHandle == nullptr || watchWindows.selectedId() != window) return;
    const bool active = eligible && canShareLiveAnalysisWatch();
    const auto cycle = analysisPairingLoopBlock();
    const uint8_t blocked = cycle == hypha::live_compare::LoopPairingBlock::aaxLoop ? 1u
        : hypha::live_compare::isAuCycle (cycle) ? 2u : 0u;
    KirinW5LevelDelta w5 {};
    int64_t endpoint = 0;
    uint32_t delay = 0;
    const bool haveW5 = active && blocked == 0 && level != nullptr && pollW5LevelDelta (*level, w5, &endpoint, &delay);
    if (haveW5 && ! w5OrdinaryWatch()) delay = 0;
    kirin_hypha_watch_time_pair_proof (hyphaHandle, active, blocked, haveW5 ? &w5 : nullptr, endpoint, delay);
}

void KirinHyphaProcessorBase::stageWatchRunSummary (uint64_t window, const KirinWatchRunSummaryV1* run) noexcept
{
    if (role != Role::Post || ! window || watchWindows.selectedId() != window) return;
    const juce::ScopedTryLock lock (handleLock);
    if (! lock.isLocked() || hyphaHandle == nullptr || watchWindows.selectedId() != window) return;
    const bool active = run && canShareLiveAnalysisWatch();
    kirin_hypha_watch_run_summary (hyphaHandle, active ? run : nullptr, active ? sizeof (*run) : 0);
}

void KirinHyphaProcessorBase::stageWatchChainAb (uint64_t window, const KirinWatchChainAbV1* menu) noexcept
{
    using namespace hypha::live_compare;
    if (! window || watchWindows.selectedId() != window || role != Role::Post) return;
    const juce::ScopedTryLock lock (handleLock);
    if (! lock.isLocked() || hyphaHandle == nullptr || watchWindows.selectedId() != window) return;
    if (menu == nullptr || isNonRealtime() || isHostRecording() || liveCompare.authority.restoring())
    { kirin_hypha_watch_chain_ab (hyphaHandle, nullptr, 0); return; }
    auto packet = *menu;
    const auto status = liveCompareStatus();
    const bool candidate = candidateCompareActive();
    const auto at = liveCompare.candidate.watchReturnProvenAt.load (std::memory_order_acquire);
    const auto now = callbackWallNanos();
    packet.format_epoch = liveCompare.formatGeneration.load (std::memory_order_acquire);
    const bool formatHeld = formatChangeHeld.load (std::memory_order_acquire);
    const bool returnProven = at && now >= at && now - at <= 1'500'000'000ull
        && !formatHeld && packet.format_epoch == liveCompare.candidate.watchReturnFormatEpoch;
    const auto rate = preparedFormat.sampleRate;
    packet.rate = std::isfinite (rate) && rate >= 8000 && rate <= 384000 ? static_cast<uint32_t> (rate) : 0u;
    const auto channels = getTotalNumInputChannels();
    packet.channels = channels == 1 || channels == 2 ? static_cast<uint8_t> (channels) : 0u;
    const bool running = heartbeatLive() && hostTransportReport() == HostTransportReport::playing
        && !candidateHostInactive() && !candidateBypassed() && !status.interrupted && !status.finishing;
    const bool qualified = candidate && status.active && running && packet.channels != 0
        && !formatHeld && status.verdict == Verdict::accepted
        && ! status.timingReentryPending && !status.preWaiting && referenceOutputSlot() == 0
        && (! status.preSelected || status.preAudible);
    if (candidate)
    {
        packet.availability = 2u; packet.placement = 2u;
        // The transient menu can expire or show a different candidate.
        // A live packet names only the PRE2 actually owned by this comparison.
        const auto& ownerPre2 = liveCompare.candidate.selectedPre;
        packet.opaque_pre2 = ownerPre2.empty() ? 0u
            : hypha::watch_reference_state::opaque ("pre2", juce::String (ownerPre2));
        packet.phase = status.active && running ? 3u : 1u;
        packet.reason = !running ? 7u : !qualified ? 6u : 0u;
        if (qualified) { packet.side = status.preAudible ? 1u : 2u; packet.audio_qualified = 1u; }
        else if (status.active && running && status.preWaiting) packet.side = 3u;
    }
    if (status.observation == RecoveryReason::formatChanged || (candidate && status.reason == RecoveryReason::formatChanged && !qualified))
    { packet.format_state = 2u; packet.reason = 4u; }
    else if (formatHeld) packet.format_state = 3u;
    else if (qualified) packet.format_state = 1u;
    if (candidateTailPending()) { packet.return_state = 1u; packet.tail_proof = 1u; }
    else if (candidateReturning()) { packet.return_state = 2u; packet.tail_proof = 1u; }
    else if (returnProven && ! candidate) { packet.return_state = 3u; packet.tail_proof = 2u; }
    else if (packet.phase == 4u) packet.return_state = 4u;
    const bool present = candidate || packet.return_state || packet.phase || packet.availability || packet.placement;
    kirin_hypha_watch_chain_ab (hyphaHandle, present ? &packet : nullptr, present ? sizeof (packet) : 0);
}

void KirinHyphaProcessorBase::stageWatchPreNeedle (uint64_t window, const hypha::metric_needle::Frame* frame) noexcept
{
    if (! window || watchWindows.selectedId() != window) return;
    const juce::ScopedTryLock lock (handleLock);
    if (! lock.isLocked() || hyphaHandle == nullptr || watchWindows.selectedId() != window) return;
    using namespace hypha::metric_needle;
    const bool post = role == Role::Post;
    const auto channels = getTotalNumInputChannels();
    const bool eligible = frame && metric (frame->face) && (channels == 1 || channels == 2)
        && ! liveCompare.authority.restoring() && ! formatChangeHeld.load (std::memory_order_acquire)
        && ! isNonRealtime() && ! isHostRecording();
    if (! eligible)
    {
        kirin_hypha_watch_pre_needle (hyphaHandle, 0, 0, 0, post, false, missing, false);
        return;
    }
    const uint8_t status = frame->status == Status::ready ? 2u : frame->status == Status::measuring ? 1u
        : frame->reason == "no_valid_value" || frame->reason == "cue_too_short" || frame->reason == "audio_too_short" ? 3u : 0u;
    const bool live = frame->context.playing && ! frame->liveMetricBusy && ! analysisPairingLoopBlocked()
        && (post ? canShareLiveAnalysisWatch() : (heartbeatLive() && hostTransportReport() == HostTransportReport::playing));
    kirin_hypha_watch_pre_needle (hyphaHandle, static_cast<uint8_t> (frame->face), status,
        frame->context.referenceRevision, post, live, frame->pre, frame->liveWindowPending);
}

void KirinHyphaProcessorBase::stageWatchMeterDetail (uint64_t window, const KirinMeterSession* meter,
    int vuZero, bool maximum, bool coveragePending) noexcept
{
    if (role != Role::Post || ! window || watchWindows.selectedId() != window) return;
    const juce::ScopedTryLock lock (handleLock);
    if (! lock.isLocked() || hyphaHandle == nullptr || watchWindows.selectedId() != window) return;
    const bool active = meter && canShareLiveAnalysisWatch();
    kirin_hypha_watch_meter_detail (hyphaHandle, active ? meter->measurement_epoch : 0,
        active ? meter->generation : 0, active ? meter->observed_frames : 0,
        hypha::meter_context::watchContextCode (meterContextPreference()),
        hypha::meter_context::stateValue (scaleModePreference()), static_cast<int8_t> (vuZero),
        maximum, coveragePending);
}

bool KirinHyphaProcessorBase::pollObservatoryFrame (KirinObservatoryFrame& out) const
{
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr && kirin_hypha_poll_observatory_frame (hyphaHandle, &out);
}

bool KirinHyphaProcessorBase::pollW5LevelDelta (const KirinObservatoryFrame& frame, KirinW5LevelDelta& out, int64_t* endpoint, uint32_t* pdc)
{
    using namespace hypha::live_compare;
    const juce::ScopedLock lock (handleLock);
    if (role != Role::Post || hyphaHandle == nullptr || frame.delta_available
        || frame.meter_stalled || frame.signal_state != KIRIN_SIGNAL_STATE_ACTIVE || !w5OrdinaryWatch()) return false;
    bool valid = false;
    liveCompare.preparation.w5.withRealtime ([&] (const W5Selection& selected) {
        const auto ticket = liveCompare.authority.ticket();
        const auto format = liveCompare.formatGeneration.load (std::memory_order_acquire);
        const auto linear = liveCompare.w5Watch.linearCurrentGeneration.load (std::memory_order_acquire);
        const auto reset = liveCompare.hostResetGeneration.load (std::memory_order_acquire);
        if (selected.ticket != ticket || selected.format != format) return;
        KirinW5LevelDelta next {};
        const auto& m = frame.meter;
        int64_t matchedEndpoint = 0;
        const auto beforeReceipt = std::chrono::steady_clock::now();
        const bool fetched = endpoint == nullptr
            ? kirin_hypha_poll_w5_level_delta (hyphaHandle, &selected.binding, ticket, m.measurement_epoch, m.generation, m.observed_frames, &next)
            : kirin_hypha_poll_w5_level_delta_watch (hyphaHandle, &selected.binding, ticket, m.measurement_epoch, m.generation, m.observed_frames, &next, &matchedEndpoint);
        if (! fetched) return;
        TimingSnapshot pre;
        pre.ownerA = selected.binding.pre_owner[0];
        pre.ownerB = selected.binding.pre_owner[1];
        pre.generation = next.pre_generation;
        liveCompare.preparation.withCurrentW5Peer (ticket, pre, [&] (const RingHeader& peer) {
            uint32_t matchedDelay = 0;
            if (next.post_pdc_generation)
            {
                TimingSnapshot current;
                const auto control = liveCompare.w5Watch.linearAcceptedControl.load (std::memory_order_acquire);
                const auto now = callbackWallNanos();
                if (!control || next.post_pdc_generation != linear
                    || nativeHostContext.reaper.currentW5Control (now) != control
                    || liveCompare.w5Watch.linearCurrentGeneration.load (std::memory_order_acquire) != linear
                    || liveCompare.w5Watch.linearCurrentHostReset.load (std::memory_order_acquire) != reset
                    || liveCompare.hostResetGeneration.load (std::memory_order_acquire) != reset
                    || !readTiming (peer.timing, current) || !current.active || current.generation != pre.generation
                    || current.ownerA != pre.ownerA || current.ownerB != pre.ownerB
                    || !current.block.w5Pdc.valid() || current.block.w5Pdc.generation != next.pre_pdc_generation
                    || !current.block.wallNanos || current.block.wallNanos > now
                    || now - current.block.wallNanos > ReaperPdcMailbox::lifetimeNanos
                    || peer.w5CurrentControl.load (std::memory_order_acquire) != current.block.w5Pdc.control
                    || peer.ownerClosed.load (std::memory_order_acquire) != 0) return;
                matchedDelay = current.block.w5Pdc.delay;
            }
            if (liveCompare.authority.ticket() == ticket && w5OrdinaryWatch()
                && liveCompare.formatGeneration.load (std::memory_order_acquire) == format)
            {
                // The Rust packet carries a remaining lifetime, not a new lease. Validation
                // must not add its elapsed time back when the UI or Watch accepts the packet.
                const auto elapsed = std::chrono::ceil<std::chrono::milliseconds> (
                    std::chrono::steady_clock::now() - beforeReceipt).count();
                if (elapsed >= next.remaining_ms) return;
                next.remaining_ms -= static_cast<uint32_t> (elapsed);
                out = next;
                if (endpoint != nullptr) *endpoint = matchedEndpoint;
                if (pdc != nullptr) *pdc = matchedDelay;
                valid = true;
            }
        });
    });
    return valid;
}

bool KirinHyphaProcessorBase::pollLevelSnapshot (
    KirinLevelSnapshot& out,
    std::vector<KirinMeterHistoryEntry>& history,
    std::array<KirinChainPoint, KIRIN_CHAIN_CAPACITY>& chain,
    size_t maxEntries, size_t maxOutputEntries,
    std::uint64_t knownChainRevision, bool latestOnly) const
{
    const auto range = std::min (maxEntries, static_cast<size_t> (KIRIN_CHAIN_CAPACITY));
    const auto capacity = std::min (maxOutputEntries, range);
    std::vector<KirinMeterHistoryEntry> candidate (capacity);
    KirinLevelSnapshot next = out;
    const auto chainCapacity = role == Role::Post
        ? (latestOnly ? 1u : KIRIN_CHAIN_CAPACITY) : 0u;
    const juce::ScopedLock sl (handleLock);
    const auto ok = hyphaHandle != nullptr
        && kirin_hypha_poll_level_snapshot (
            hyphaHandle, KIRIN_LEVEL_SNAPSHOT_VERSION, static_cast<uint32_t> (range),
            candidate.data(), static_cast<uint32_t> (capacity), knownChainRevision,
            chain.data(), chainCapacity, &next);
    if (! ok || next.history_count > capacity)
        return false;
    candidate.resize (next.history_count);
    out = next;
    history = std::move (candidate);
    return true;
}

bool KirinHyphaProcessorBase::pollMeterHistory (
    uint8_t resolution,
    std::vector<KirinMeterHistoryEntry>& out,
    size_t maxEntries,
    size_t maxOutputEntries) const
{
    const auto boundedRange = std::min (maxEntries,
                                        static_cast<size_t> (KIRIN_METER_HISTORY_MAX_ENTRIES));
    const auto boundedOutput = std::min (maxOutputEntries, boundedRange);
    out.resize (boundedOutput);
    uint32_t count = 0;
    const juce::ScopedLock sl (handleLock);
    const auto ok = hyphaHandle != nullptr
                 && kirin_hypha_poll_meter_history_decimated (
                        hyphaHandle, resolution, static_cast<uint32_t> (boundedRange),
                        out.data(), static_cast<uint32_t> (boundedOutput), &count);
    if (! ok)
    {
        out.clear();
        return false;
    }
    out.resize (count);
    return true;
}

bool KirinHyphaProcessorBase::pollMeterDeltaHistory (
    uint8_t resolution,
    std::vector<KirinMeterHistoryEntry>& out,
    size_t maxEntries,
    size_t maxOutputEntries) const
{
    const auto boundedRange = std::min (maxEntries,
                                        static_cast<size_t> (KIRIN_METER_HISTORY_MAX_ENTRIES));
    const auto boundedOutput = std::min (maxOutputEntries, boundedRange);
    out.resize (boundedOutput);
    uint32_t count = 0;
    const juce::ScopedLock sl (handleLock);
    const auto ok = hyphaHandle != nullptr
                 && kirin_hypha_poll_meter_delta_history_decimated (
                        hyphaHandle, resolution, static_cast<uint32_t> (boundedRange),
                        out.data(), static_cast<uint32_t> (boundedOutput), &count);
    if (! ok)
    {
        out.clear();
        return false;
    }
    out.resize (count);
    return true;
}

bool KirinHyphaProcessorBase::resetMeterSession()
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr || !kirin_hypha_reset_meter_session (hyphaHandle)) return false;
    analysisPresentationReset.fetch_add (1, std::memory_order_release);
    return true;
}

bool KirinHyphaProcessorBase::clearMeterPeakClipHolds()
{
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr && kirin_hypha_clear_meter_peak_clip_holds (hyphaHandle);
}

juce::String KirinHyphaProcessorBase::hybridVuCalibrationScope() const
{
    const juce::ScopedLock lock (handleLock);
    if (! writesEnabled.load (std::memory_order_acquire) || hyphaHandle == nullptr) return {};
    std::array<char, 65> project {}, instance {}; // full legal 64 bytes plus the NUL
    if (! kirin_hypha_get_vu_calibration_locator (hyphaHandle,
            project.data(), project.size(), instance.data(), instance.size())) return {};
    return hypha::vu_calibration::scopeKey (juce::String::fromUTF8 (project.data()),
                                          juce::String::fromUTF8 (instance.data()));
}

int KirinHyphaProcessorBase::refreshHybridVuCalibration()
{
    jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());
    return hybridVuCalibration.read (hybridVuCalibrationScope(),
                                    juce::Time::getApproximateMillisecondCounter());
}

bool KirinHyphaProcessorBase::setHybridVuCalibration (int value, const juce::String& expectedScope)
{
    jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());
    const auto scope = hybridVuCalibrationScope();
    return scope.isNotEmpty() && scope == expectedScope && hybridVuCalibration.set (
        scope, value, juce::Time::getApproximateMillisecondCounter());
}

hypha::ui_write::Receipt KirinHyphaProcessorBase::setHybridVuCalibrationDeferred (int value, const juce::String& expectedScope)
{
    jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());
    const auto scope = hybridVuCalibrationScope();
    if (scope.isEmpty() || scope != expectedScope) return {};
    return hybridVuCalibration.setDeferred(scope,value);
}
