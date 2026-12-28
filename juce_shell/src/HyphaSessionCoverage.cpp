#include "HyphaDisplayNumber.h"
#include "HyphaObservatoryView.h"
#include "HyphaObservationEquality.h"
#include "HyphaLevelStoppedLra.h"
#include <cmath>
#include <cstring>
#include <limits>
namespace hypha::observatory
{
namespace
{
using session_presentation::covers;

auto displayedSummary (const KirinMeterSession& meter) noexcept
{
    return std::tie (meter.lufs_i, meter.lra, meter.max_true_peak, meter.plr, meter.song_psr);
}

bool pendingSummary (const KirinMeterSession& meter, const KirinMeterSessionV2* coverage) noexcept
{
    if (meter.active_frames == 0) return false;
    return coverage == nullptr || ! covers (*coverage, meter)
        || coverage->summary_status == KIRIN_SESSION_SUMMARY_PENDING_TAIL;
}
}

void View::invalidateSessionPresentation()
{
    sessionPresentation.invalidate();
    const bool changed = haveSessionCoverage;
    haveSessionCoverage = false;
    if (changed) repaint (bodyArea);
}

bool View::retainSessionPoll (const KirinObservatoryFrame* frame,
    const KirinMeterSessionV2* coverage, unsigned status, bool packetReady, double nowMs)
{
    // The last reading before a stop reaches the screen even when no later poll changes it.
    if (levelReadout.takeDue (nowMs)) repaint (bodyArea);
    if (hybridVuVisible() && vuNumericReadout.takeDue (nowMs)) repaint();
    const auto decision = sessionPresentation.decide ({ frame, coverage, status, packetReady }, nowMs);
    sessionBusyForCapture = status == KIRIN_SNAPSHOT_BUSY;
    if (decision == session_presentation::Decision::retain) return true;
    if (decision == session_presentation::Decision::accept && coverage != nullptr)
        setSessionCoverage (*coverage);
    else
        invalidateSessionPresentation();
    return false;
}

void View::setSessionCoverage (const KirinMeterSessionV2& value)
{
    if (value.version != 2 || value.struct_size != sizeof (value)
        || value.summary_status > KIRIN_SESSION_SUMMARY_PENDING_TAIL) return;
    const bool wasCovered = haveSessionCoverage && frameAvailable
        && covers (sessionCoverage, observatoryFrame.meter);
    const bool isCovered = frameAvailable && covers (value, observatoryFrame.meter);
    const bool changed = ! haveSessionCoverage || wasCovered != isCovered
        || (isCovered && (sessionCoverage.summary_status != value.summary_status
            || std::memcmp (sessionCoverage.reserved, value.reserved, sizeof (value.reserved)) != 0
            || ! observation_equality::fields (displayedSummary (sessionCoverage.session),
                                               displayedSummary (value.session))));
    // Keep the entire publication for later frame/inspection adoption, even when not repainting.
    sessionCoverage = value;
    haveSessionCoverage = true;
    if (changed) repaint (bodyArea);
}
const KirinMeterSession& View::cumulativeMeterForDisplay() const noexcept
{
    return haveSessionCoverage && frameAvailable
        && covers (sessionCoverage, observatoryFrame.meter)
        ? sessionCoverage.session : observatoryFrame.meter;
}
bool View::sessionSummaryPending() const noexcept
{
    return frameAvailable && pendingSummary (observatoryFrame.meter,
        haveSessionCoverage ? &sessionCoverage : nullptr);
}
bool View::settledPausedCoverage() const noexcept
{
    if (! frameAvailable || ! haveSessionCoverage || levelInspection.held()) return false;
    const auto& meter = observatoryFrame.meter;
    const auto& scope = sessionCoverage;
    return meter.state == KIRIN_METER_SESSION_PAUSED && scope.session.state == KIRIN_METER_SESSION_PAUSED
        && scope.summary_status == KIRIN_SESSION_SUMMARY_COMPLETE && covers (scope, meter)
        && scope.processed_frames == meter.active_frames && meter.active_frames > 0
        && scope.pending_frames == 0 && scope.session.observed_frames == meter.observed_frames
        && meter.observed_frames == meter.active_frames;
}
void View::refreshStoppedMaximumHost()
{
    const bool current = onStoppedMaximumHost && onStoppedMaximumHost();
    if (current == lastStoppedMaximumHostForPaint) return;
    lastStoppedMaximumHostForPaint = current;
    repaint (bodyArea);
}
bool View::stoppedSessionProofMatches() const
{
    return onStoppedMaximumHost && onStoppedMaximumHost()
        && frameAvailable && haveSessionCoverage && ! levelInspection.held()
        && observatoryFrame.signal_state == KIRIN_SIGNAL_STATE_INACTIVE
        && observatoryFrame.meter.state == KIRIN_METER_SESSION_PAUSED
        && sessionCoverage.session.state == KIRIN_METER_SESSION_PAUSED
        && covers (sessionCoverage, observatoryFrame.meter)
        && sessionCoverage.session.active_frames == observatoryFrame.meter.active_frames
        && sessionCoverage.session.observed_frames == observatoryFrame.meter.observed_frames;
}
bool View::stoppedLoudnessCoverage() const
{
    return stoppedSessionProofMatches() && sessionCoverage.pending_frames > 0
        && sessionCoverage.reserved[5] == 1u;
}
std::optional<double> View::stoppedMaximumCoverage() const
{
    if (! stoppedSessionProofMatches() || sessionCoverage.reserved[0] != 1u) return {};
    const auto* b = sessionCoverage.reserved;
    const auto bits = std::uint32_t (b[1]) | (std::uint32_t (b[2]) << 8)
                    | (std::uint32_t (b[3]) << 16) | (std::uint32_t (b[4]) << 24);
    static_assert (sizeof (float) == sizeof (bits) && std::numeric_limits<float>::is_iec559);
    float value;
    std::memcpy (&value, &bits, sizeof (value));
    if (! std::isfinite (value) || std::abs (value) > 400.0f) return {};
    return double (value);
}
juce::String View::sessionMaximumBoundText (const KirinMeterSession* displayed) const
{
    const auto value = (displayed != nullptr ? *displayed : cumulativeMeterForDisplay()).max_true_peak;
    if ((! sessionSummaryPending() && ! settledPausedCoverage())
        || stoppedMaximumCoverage() || ! std::isfinite (value)
        || value < -400.0 || value > 400.0) return {};
    const auto tenths = std::floor (value * 10.0);
    auto lower = tenths / 10.0;
    if (lower > value) lower = (tenths - 1.0) / 10.0;  // FP rounding must not raise a lower bound
    if (std::fpclassify (lower) == FP_ZERO) lower = 0.0;
    return hypha::display_number::fixedAscii (lower, 1).replace ("-", juce::String::fromUTF8 (u8"−"));
}
juce::String View::sessionSummaryScope() const
{
    const auto& shown = cumulativeMeterForDisplay();
    const auto exactPeak = stoppedMaximumCoverage();
    const bool finiteBound = std::isfinite (shown.max_true_peak) && std::abs (shown.max_true_peak) <= 400.0;
    const bool stopped = stoppedSessionProofMatches();
    if (! sessionSummaryPending())
    {
        if (! settledPausedCoverage()) return {};
        if (exactPeak)
        {
            const bool haveI = std::isfinite (shown.lufs_i);
            const bool haveLra = stopped_lra::shownState (observatoryFrame, shown) == KIRIN_LRA_READY
                && std::isfinite (shown.lra);
            if (! haveI) return haveLra ? "I and PLR pending." : "I, LRA and PLR pending.";
            if (! haveLra) return "LRA pending.";
            return {}; // All four numerical readings have their own place. No success notice.
        }
        if (observatoryFrame.signal_state == KIRIN_SIGNAL_STATE_BYPASSED)
            return finiteBound ? "Bypassed. MAX TP is a lower bound." : "Bypassed. Final peak pending.";
        if (! stopped)
            return finiteBound ? "Checking DAW stop. MAX TP is a lower bound." : "Checking DAW stop. Final peak pending.";
        return finiteBound ? "Final peak pending. MAX TP is a lower bound." : "Final peak pending.";
    }
    if (! haveSessionCoverage || ! covers (sessionCoverage, observatoryFrame.meter))
        return finiteBound ? "Session result pending. MAX TP is a lower bound." : "Session result pending.";
    if (stoppedLoudnessCoverage())
        return exactPeak ? "PLR pending."
                         : finiteBound ? "Final peak pending. MAX TP is a lower bound." : "Final peak pending.";
    if (exactPeak) return "I and LRA so far. PLR pending.";
    if (observatoryFrame.meter.state == KIRIN_METER_SESSION_PAUSED && ! stopped)
        return finiteBound ? "Checking DAW stop. I and LRA so far. MAX TP is a lower bound."
                           : "Checking DAW stop. I and LRA so far.";
    return finiteBound ? "I and LRA so far. MAX TP is a lower bound." : "I and LRA so far. Final peak pending.";
}
capture::PresentationStamp View::capturePresentationStamp() const noexcept
{
    if (selectedDomain == Domain::time)
        return { timePresentation.available() ? timePresentation.packet().revision : 0,
                 timePresentation.revision(), analysisPage == analysis_navigation::Page::meters
                     || analysisPage == analysis_navigation::Page::attack };
    if (selectedDomain == Domain::level && levelInspection.held())
    {
        if (! levelInspection.packetFrameAvailable)
            return { levelInspection.snapshot.empty() ? 0 : levelInspection.snapshot.back().last_observed_frames,
                     levelInspection.generation, false };
        return { levelInspection.packetFrame.meter.observed_frames,
                 levelInspection.packetFrame.meter.generation,
                 pendingSummary (levelInspection.packetFrame.meter,
                     levelInspection.haveSessionCoverage ? &levelInspection.sessionCoverage : nullptr) };
    }
    return { frameAvailable ? observatoryFrame.meter.observed_frames : 0,
             frameAvailable ? observatoryFrame.meter.generation : 0,
             ! recordBodyActive() && sessionSummaryPending() };
}
}
