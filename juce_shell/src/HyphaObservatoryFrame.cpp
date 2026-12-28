#include "HyphaObservatoryView.h"
#include "HyphaObservationEquality.h"

#include <cmath>

namespace hypha::observatory
{
void View::setCandidateMeasurementIsolated (bool isolated)
{
    if (nowReadout.setIsolation (isolated))
        repaint (bodyArea);
}

void View::observeLatestHistoryEntry (const KirinMeterHistoryEntry& newest) noexcept
{
    nowReadout.accept (target() == ObservationTarget::delta,
                       newest.measurement_epoch, newest.generation, newest.last_observed_frames);
}

namespace
{
bool sameMeterSession (const KirinMeterSession& a, const KirinMeterSession& b) noexcept
{
    return a.generation == b.generation && a.measurement_epoch == b.measurement_epoch
        && a.sample_rate == b.sample_rate && a.channels == b.channels && a.layout_id == b.layout_id
        && observation_equality::field (a.channel_positions, b.channel_positions);
}
}

// One publication owns LEVEL's current values, history and chain. A non-blocking acquisition
// miss is not an empty publication. Keep the entire last packet, including an inspected HOLD.
// Only a completed replacement or an observed lifecycle boundary may retire that packet.
void View::setLevelObservation (const KirinLevelSnapshot* packet,
                                std::vector<KirinMeterHistoryEntry> entries,
                                const KirinChainPoint* points,
                                const KirinObservatoryFrame* fallback)
{
    if (packet != nullptr && packet->version == KIRIN_LEVEL_SNAPSHOT_VERSION
        && packet->frame.version == KIRIN_OBSERVATORY_FRAME_VERSION
        && packet->history_count == entries.size())
    {
        const bool changedSession = ! frameAvailable
            || ! sameMeterSession (observatoryFrame.meter, packet->frame.meter)
            || packet->frame.meter.state == KIRIN_METER_SESSION_EMPTY;
        const bool changedState = observatoryFrame.signal_state != packet->frame.signal_state
            || observatoryFrame.meter.state != packet->frame.meter.state;
        if (changedSession)
        {
            if (levelInspection.held()) resumeLevelHistory();
            setHistory ({});
        }
        if (changedSession || changedState
            || observatoryFrame.comparison_identity != packet->frame.comparison_identity)
            clearChainObservation(); // A complete POST packet may still have a busy PRE-chain writer.
        setObservatoryFrame (packet->frame, true);
        setHistory (packet->frame.meter.state == KIRIN_METER_SESSION_EMPTY
                        ? std::vector<KirinMeterHistoryEntry> {} : std::move (entries));
        if (packet->chain_updated != 0u && packet->frame.meter.state != KIRIN_METER_SESSION_EMPTY)
            setChainObservation (packet->chain, points);
        return;
    }
    if (fallback == nullptr || fallback->version != KIRIN_OBSERVATORY_FRAME_VERSION)
        return;
    if (timePresentation.observeInput (fallback->signal_state == KIRIN_SIGNAL_STATE_ACTIVE
                                      && fallback->meter_stalled == 0u))
        repaint (bodyArea);
    const bool changedSession = ! frameAvailable
        || ! sameMeterSession (observatoryFrame.meter, fallback->meter)
        || fallback->meter.state == KIRIN_METER_SESSION_EMPTY;
    const bool changedState = observatoryFrame.signal_state != fallback->signal_state
        || observatoryFrame.meter.state != fallback->meter.state;
    // Comparison generation also advances on transient PRE availability. Only its producer
    // identity is a binding boundary; an unrelated delta status must not erase POST history.
    const bool changedBinding = observatoryFrame.comparison_identity != fallback->comparison_identity;
    // Whether the meter advances, and whether a Record went past its first pass, are local facts
    // of this poll; they change the footer without retiring any observation.
    // Standalone progress can retire a live readout, not restart it with an old
    // LEVEL packet. Only the next complete publication resumes its values.
    const auto heldMeterStall = static_cast<std::uint8_t> (observatoryFrame.meter_stalled != 0u
                                                           || fallback->meter_stalled != 0u);
    const bool changedProgress = observatoryFrame.meter_stalled != heldMeterStall
        || observatoryFrame.record_first_pass_only != fallback->record_first_pass_only;
    if (! changedSession && ! changedState && ! changedBinding)
    {
        if (! changedProgress) return;
        auto retained = observatoryFrame;
        retained.meter_stalled = heldMeterStall;
        retained.record_first_pass_only = fallback->record_first_pass_only;
        setObservatoryFrame (retained, true);
        return;
    }
    if (! changedSession)
    {
        // Availability is not a new observation. Keep the accepted numeric/history cutoff,
        // including absolute HOLD, while exposing the current pause/bypass fact accurately.
        auto retained = observatoryFrame;
        retained.signal_state = fallback->signal_state;
        retained.meter.state = fallback->meter.state;
        retained.comparison_state = fallback->comparison_state;
        retained.comparison_reason = fallback->comparison_reason;
        retained.comparison_generation = fallback->comparison_generation;
        retained.comparison_identity = fallback->comparison_identity;
        retained.meter_stalled = heldMeterStall;
        retained.record_first_pass_only = fallback->record_first_pass_only;
        retained.delta_available = 0u;
        clearChainObservation();
        setObservatoryFrame (retained, true);
        return;
    }
    // Only an empty/reset/format identity boundary retires absolute history. Never attach
    // the old packet's history or HOLD to a standalone publication from another session.
    if (levelInspection.held()) resumeLevelHistory();
    auto replacement = *fallback;
    replacement.delta_available = 0u;
    setObservatoryFrame (replacement, true);
    setHistory ({});
    clearChainObservation();
}

std::uint64_t View::levelChainRevision (bool latestOnly) const noexcept
{
    const auto version = latestOnly ? KIRIN_CHAIN_VERSION_LATEST : KIRIN_CHAIN_VERSION;
    return chainSnapshotAvailable && chainSnapshot.version == version ? chainSnapshot.revision : 0u;
}

void View::setChainObservation (const KirinChainSnapshot& value,
                                const KirinChainPoint* points)
{
    const auto valid = ((value.version == KIRIN_CHAIN_VERSION
                             && value.count <= KIRIN_CHAIN_CAPACITY)
                        || (value.version == KIRIN_CHAIN_VERSION_LATEST
                             && value.count <= 1u))
                    && (value.count == 0u || points != nullptr);
    if (! valid)
    {
        clearChainObservation();
        return;
    }
    if (levelInspection.held() && levelInspection.chainSnapshot.binding != 0u
        && (levelInspection.chainSnapshot.binding != value.binding
            || value.status == KIRIN_CHAIN_SUPPRESSED))
        resumeLevelHistory();
    if (chainSnapshotAvailable && chainSnapshot.revision == value.revision
        && chainSnapshot.version == value.version)
        return;
    chainSnapshot = value;
    if (value.count == 0u)
        chainPoints.clear();
    else
        chainPoints.assign (points, points + value.count);
    chainSnapshotAvailable = true;
    repaint (bodyArea);
}

void View::clearChainObservation()
{
    if (! chainSnapshotAvailable && chainPoints.empty())
        return;
    if (levelInspection.held() && levelInspection.chainSnapshot.binding != 0u)
        resumeLevelHistory();
    chainSnapshot = {};
    chainPoints.clear();
    chainSnapshotAvailable = false;
    repaint (bodyArea);
}

void View::setMeterSnapshot (const KirinMeterSession& value, bool available)
{
    const auto previous = observatoryFrame;
    const auto previousState = footerStatusText();
    const auto previouslyAvailable = frameAvailable;
    observatoryFrame.version = KIRIN_OBSERVATORY_FRAME_VERSION;
    observatoryFrame.meter = value;
    observatoryFrame.signal_state = value.state == KIRIN_METER_SESSION_ACTIVE
        ? KIRIN_SIGNAL_STATE_ACTIVE : KIRIN_SIGNAL_STATE_INACTIVE;
    const auto elapsed = value.sample_rate > 0
        ? static_cast<double> (value.active_frames) / static_cast<double> (value.sample_rate) : 0.0;
    timePresentation.observeInput (observatoryFrame.signal_state == KIRIN_SIGNAL_STATE_ACTIVE);
    observatoryFrame.lra_elapsed_seconds = elapsed;
    observatoryFrame.lra_state = value.state == KIRIN_METER_SESSION_EMPTY
        ? KIRIN_LRA_UNAVAILABLE
        : elapsed < 60.0 ? KIRIN_LRA_WARMING
                         : std::isfinite (value.lra) ? KIRIN_LRA_READY : KIRIN_LRA_UNAVAILABLE;
    frameAvailable = available;
    const bool storedMono = monoSumHistory.append (value);
    if (previouslyAvailable != available || storedMono
        || ! observation_equality::same (previous, observatoryFrame))
    {
        repaint (bodyArea);
        repaintFooterIfChanged (previousState);
    }
}

void View::setDeltaSnapshot (const KirinDelta& value, bool available)
{
    if ((observatoryFrame.delta_available != 0u) == available
        && observation_equality::same (observatoryFrame.delta, value))
        return;
    observatoryFrame.delta = value;
    observatoryFrame.delta_available = available ? 1u : 0u;
    repaint (bodyArea);
}

void View::setObservatoryFrame (const KirinObservatoryFrame& value, bool available)
{
    if (! available || value.version != KIRIN_OBSERVATORY_FRAME_VERSION)
        return;
    if (timePresentation.observeInput (value.signal_state == KIRIN_SIGNAL_STATE_ACTIVE
                                      && value.meter_stalled == 0u))
        repaint (bodyArea);
    // This is the entry point the plug-in uses. Anything a snapshot has to be stored into has to
    // be stored here, not only in setMeterSnapshot, which nothing but tests calls.
    const bool storedMono = monoSumHistory.append (value.meter);
    if (! storedMono && frameAvailable
        && observation_equality::same (observatoryFrame, value))
        return;
    const auto previousState = footerStatusText();
    const bool wasStopped = levelStopped();
    const bool comparisonChanged = target() == ObservationTarget::delta
        && (observatoryFrame.comparison_identity != value.comparison_identity
            || observatoryFrame.comparison_generation != value.comparison_generation);
    const bool historyIdentityChanged = observatoryFrame.meter.generation != value.meter.generation
        || observatoryFrame.meter.measurement_epoch != value.meter.measurement_epoch
        || observatoryFrame.meter.state != value.meter.state;
    if (frameAvailable && ! sameMeterSession (observatoryFrame.meter, value.meter))
    {
        retireTimePresentation (true);
        clearRunSummary();
    }
    else if (frameAvailable && observatoryFrame.comparison_identity != value.comparison_identity)
        retireTimePresentation (false);
    observatoryFrame = value;
    frameAvailable = true;
    if (chainSnapshotAvailable && ! chainPoints.empty()
        && (chainPoints.back().post_epoch != value.meter.measurement_epoch
            || chainPoints.back().post_generation != value.meter.generation))
        clearChainObservation();
    if (levelInspection.held() && (comparisonChanged || ! levelInspection.matches (value.meter)))
        resumeLevelHistory();
    else if (historyIdentityChanged || wasStopped != levelStopped()) updateLevelHistoryControls();
    repaint (bodyArea);
    repaintFooterIfChanged (previousState);
}

void View::setRecordDisplay (const KirinRecordDisplay& value, bool available)
{
    if (recordDisplayAvailable == available
        && (! available || observation_equality::same (recordDisplay, value)))
        return;
    const auto previouslyShowing = recordDisplayShowing();
    const auto previousState = footerStatusText();
    recordDisplay = value;
    recordDisplayAvailable = available;
    const auto showing = recordDisplayShowing();
    if (previouslyShowing != showing)
    {
        updateVuVisibility();
        resized(); // preserve the record view's own metrics; the ordinary CURRENT/MAX belongs to LEVEL
    }
    if (previouslyShowing != showing && onRecordBodyOwnershipChange)
        onRecordBodyOwnershipChange (showing);
    if (previouslyShowing || showing)
    {
        ++recordBodyInvalidations;
        layoutLevelHistoryControls();
        repaint (bodyArea);
    }
    // The footer names the Record's phase on every domain; after Stop it may be the only change.
    repaintFooterIfChanged (previousState);
}

bool View::recordDisplayShowing() const noexcept
{
    // Record completion lives on the footer. LEVEL is the existing result inspection page;
    // TIME/FREQ/SPACE keep their selected measurement and navigation.
    if (! recordDisplayAvailable || selectedDomain != Domain::level)
        return false;
    return recordDisplay.phase == KIRIN_RECORD_DISPLAY_FINALIZING
        || recordDisplay.phase == KIRIN_RECORD_DISPLAY_RESULT_HOLD
        || recordDisplay.phase == KIRIN_RECORD_DISPLAY_UNAVAILABLE;
}

bool View::currentFactsAvailable() const noexcept
{
    return frameAvailable
        && observatoryFrame.signal_state == KIRIN_SIGNAL_STATE_ACTIVE
        && observatoryFrame.meter.state == KIRIN_METER_SESSION_ACTIVE
        && observatoryFrame.meter_stalled == 0u;
}

bool View::cumulativeFactsAvailable() const noexcept
{
    return frameAvailable && observatoryFrame.meter.state != KIRIN_METER_SESSION_EMPTY;
}

bool View::w5LevelVisible() const noexcept
{
    return role == Role::post && selectedDomain == Domain::level && target() == ObservationTarget::delta
        && !captureFrame && !recordDisplayShowing() && !levelInspection.held()
        && !(experienceFamily() == ExperienceFamily::compactMeter && compactShowsMaximum);
}

void View::setW5Level (const KirinObservatoryFrame& frame, const KirinW5LevelDelta* packet)
{
    if (w5Level.set (frame, w5LevelVisible() ? packet : nullptr, juce::Time::getMillisecondCounterHiRes()))
        repaint (bodyArea);
}

void View::expireW5Level()
{
    if (w5Level.clearIfExpired (juce::Time::getMillisecondCounterHiRes()))
        repaint (bodyArea);
}

bool View::deltaFactsAvailable() const noexcept
{
    return currentFactsAvailable()
        && observatoryFrame.delta.mode == KIRIN_DELTA_MODE_ACTIVE
        && observatoryFrame.delta_available != 0u;
}

// A moment without a current difference (a cycle wrap, a late PRE) does not unmeasure the past.
// Rust retires the rows with their pair; without a pair or a comparable format nothing is shown.
bool View::levelHistoryFactsAvailable() const noexcept
{
    if (target() != ObservationTarget::delta || deltaFactsAvailable()) return true;
    const auto reason = observatoryFrame.comparison_reason;
    return frameAvailable && (! history.empty() || levelInspection.held())
        && reason != KIRIN_COMPARISON_REASON_NO_PAIR && reason != KIRIN_COMPARISON_REASON_LAYOUT_MISMATCH
        && reason != KIRIN_COMPARISON_REASON_LAYOUT_UNKNOWN && reason != KIRIN_COMPARISON_REASON_AUDITION_ACTIVE
        && reason != KIRIN_COMPARISON_REASON_UNSUPPORTED_VIEW && reason != KIRIN_COMPARISON_REASON_UNSUPPORTED_METRIC;
}

observatory_world::State View::worldState() const noexcept
{
    observatory_world::State state;
    state.role = role;
    state.domain = selectedDomain;
    state.density = currentPreset().density;
    state.active = currentFactsAvailable();
    state.connection = connectionState;
    state.guidePresent = guidePresence() == GuidePresence::present;
    state.capture = captureFrame;
    state.jungle = jungleAppearance;
    state.energy = state.active && std::isfinite (observatoryFrame.meter.lufs_m)
        ? static_cast<float> (juce::jlimit (
            0.0, 1.0, (observatoryFrame.meter.lufs_m + 48.0) / 48.0)) : 0.0f;
    state.direction = state.active && std::isfinite (observatoryFrame.meter.balance_db)
        ? static_cast<float> (juce::jlimit (
            -1.0, 1.0, observatoryFrame.meter.balance_db / 12.0)) : 0.0f;
    return state;
}

void View::repaintFooterIfChanged (const juce::String& previous)
{
    // The footer names the Record's phase and the live state. Whichever input changed its text, the
    // footer redraws; nothing else on screen may be changing (a stopped transport after Stop).
    if (previous == footerStatusText())
        return;
    ++footerInvalidations;
    repaint (sessionArea);
}
}
