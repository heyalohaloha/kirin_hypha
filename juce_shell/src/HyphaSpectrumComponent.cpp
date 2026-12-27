#include "HyphaSpectrumComponent.h"
#include "HyphaSpectrumCadenceProfile.h"

#include "HyphaSpectrumGeometry.h"
#include "HyphaSpectrumPresentation.h"
#include "HyphaSpectrumScope.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace hypha
{
namespace
{
    template <size_t Size>
    bool finiteBins (const float (&values)[Size]) noexcept
    {
        return std::all_of (std::begin (values), std::end (values),
                            [] (float value) { return std::isfinite (value); });
    }

    bool validSnapshot (const KirinSpectrumView& view, bool absoluteObservation) noexcept
    {
        const bool validLayout = view.sample_rate >= 8000u
            && view.sample_rate <= 384000u
            && spectrum_scope::validLayout (view.sample_rate, view.aperture_samples, view.fft_size,
                                            view.approximate_below_hz)
            && std::isfinite (view.min_hz)
            && std::isfinite (view.max_hz)
            && view.min_hz > 0.0f
            && view.max_hz > view.min_hz
            && view.channel_mode <= KIRIN_SPECTRUM_CHANNEL_SIDE
            && (view.channels == 1u || view.channels == 2u)
            && ! (view.channel_mode == KIRIN_SPECTRUM_CHANNEL_SIDE && view.channels != 2u)
            && finiteBins (view.post_dbfs);
        if (! validLayout)
            return false;
        if (absoluteObservation)
            return view.post_has_data != 0;
        return view.has_data != 0
            && view.status == KIRIN_SPECTRUM_ACTIVE
            && finiteBins (view.pre_dbfs)
            && finiteBins (view.display_db);
    }

    bool sameFloatBits (float left, float right) noexcept
    {
        return std::memcmp (&left, &right, sizeof (float)) == 0;
    }

    bool sameLayoutDefinition (const KirinSpectrumView& left,
                               const KirinSpectrumView& right) noexcept
    {
        return left.sample_rate == right.sample_rate
            && left.aperture_samples == right.aperture_samples
            && left.fft_size == right.fft_size
            && sameFloatBits (left.approximate_below_hz, right.approximate_below_hz)
            && left.channel_mode == right.channel_mode
            && left.channels == right.channels
            && left.analysis_view == right.analysis_view
            && sameFloatBits (left.min_hz, right.min_hz)
            && sameFloatBits (left.max_hz, right.max_hz);
    }
}

SpectrumComponent::SpectrumComponent()
    : SpectrumComponent ([] { return juce::Time::getMillisecondCounterHiRes(); }) {}

SpectrumComponent::SpectrumComponent (ReceiptClock clock)
    : receiptClock (clock ? std::move (clock)
                         : ReceiptClock ([] { return juce::Time::getMillisecondCounterHiRes(); }))
{
    setInterceptsMouseClicks (true, true);
    addChildComponent (averageButton);
    averageButton.onClick = [this] { showAverageMenu(); };
}

bool SpectrumComponent::currentSnapshotValid() const noexcept
{
    return haveSnapshot && ! comparisonBlocked() && (midSideObservation
        ? midSideSnapshotValid
        : validSnapshot (snapshot, absoluteObservation));
}

bool SpectrumComponent::currentPostSnapshotValid() const noexcept
{
    return haveSnapshot && ! midSideObservation && validSnapshot (snapshot, true);
}

void SpectrumComponent::setAnalysisOwnerNames (const juce::String& names)
{
    if (analysisOwnerNames == names)
        return;
    analysisOwnerNames = names;
    repaint();
}

void SpectrumComponent::setGuideFrequencyOverlay (
    const guide_frequency::Overlay& next)
{
    if (guide_frequency::equivalent (guideOverlay, next))
        return;
    guideOverlay = next;
    repaint();
}

void SpectrumComponent::refreshStoppedStatus (uint8_t status)
{
    // Preserve the stopped curves and cutoff; let explicit non-active status through.
    if (status != KIRIN_SPECTRUM_ACTIVE && (! haveSnapshot || snapshot.status != status))
    {
        snapshot.status = status;
        haveSnapshot = true;
        repaint();
    }
}

void SpectrumComponent::setSnapshot (const KirinSpectrumView& next)
{
    // POST-only facts also arrive with has_data == 0.
    if (! signalActive) { refreshStoppedStatus (next.status); return; }
    if (haveSnapshot && std::memcmp (&snapshot, &next, sizeof (snapshot)) == 0)
        return;
    const bool nextValid = validSnapshot (next, absoluteObservation);
    if (resumeCurve && haveSnapshot && havePendingSnapshot && validSnapshot (pendingSnapshot, absoluteObservation))
    {
        if (! nextValid)
        {
            snapshot.status = next.status;
            repaint();
            return; // Preserve the old cutoff as a fence across an unavailable poll.
        }
        if (sameLayoutDefinition (pendingSnapshot, next) // only the value held at the stop is old
            && next.presentation_end_samples == pendingSnapshot.presentation_end_samples) return;
    }
    const bool layoutChanged = nextValid && haveInteractionDefinition
        && ! sameLayoutDefinition (interactionDefinition, next);
    if (layoutChanged)
    { clearInteractionState(); backdrop.invalidate(); absoluteHistory.clear(); peakFall.clear(); }
    snapshot = next;
    spectrumContinuity = 0;
    midSideObservation = false;
    midSideSnapshotValid = false;
    haveSnapshot = true;
    if (next.channel_mode <= KIRIN_SPECTRUM_CHANNEL_SIDE)
        channelMode = next.channel_mode;
    if (next.channels == 1u || next.channels == 2u)
        inputChannels = next.channels;
    modeActionNotice.clear();
    modeActionNoticeUntilMs = 0.0;
    // Retain validated POST bins independently of delta readiness. The callback's Cycle
    // reason may reach the editor before the next spectrum publication.
    if (nextValid || validSnapshot (next, true))
    {
        if (nextValid)
        {
            interactionDefinition = next;
            haveInteractionDefinition = true;
        }
        std::copy (std::begin (snapshot.pre_dbfs), std::end (snapshot.pre_dbfs), readoutPre.begin());
        std::copy (std::begin (snapshot.post_dbfs), std::end (snapshot.post_dbfs), readoutPost.begin());
        const auto raw = spectrum_delta::select (snapshot, shapeObservation, {});
        readoutDelta = raw.values;
        displayedDeltaValid = averagedDeltaValid = pendingDeltaValid = raw.valid;
        readoutDeltaValid = raw.valid;
        pendingPre = readoutPre;
        pendingPost = readoutPost;
        pendingDelta = readoutDelta;
        displayedPre = spectrum_display::spatial (pendingPre, snapshot.min_hz, snapshot.max_hz, displaySettings[display_settings::smooth]);
        displayedPost = spectrum_display::spatial (pendingPost, snapshot.min_hz, snapshot.max_hz, displaySettings[display_settings::smooth]);
        displayedDelta = spectrum_display::spatial (pendingDelta, snapshot.min_hz, snapshot.max_hz,
            shapeObservation && displaySettings[display_settings::smooth] == 0 ? 1 : displaySettings[display_settings::smooth], &pendingDeltaValid);
        pendingDeltaValid = displayedDeltaValid;
        if (nextValid || live_compare::isAuCycle (pairingLoopBlock))
            absoluteHistory.append (snapshot);
        if (nextValid && ! absoluteObservation)
        {
            if (focusTrail == nullptr)
                focusTrail = std::make_unique<spectrum_focus::FocusTrailHistory>();
            focusTrail->append (snapshot.presentation_end_samples,
                                snapshot.sample_rate,
                                pendingDelta, pendingDeltaValid, pendingTold());
        }
    }
    else
    {
        displayedPre.fill (0.0f);
        displayedPost.fill (0.0f);
        displayedDelta.fill (0.0f);
        readoutPre.fill (0.0f);
        readoutPost.fill (0.0f);
        readoutDelta.fill (0.0f);
        pendingPre.fill (0.0f);
        pendingPost.fill (0.0f);
        pendingDelta.fill (0.0f);
        displayedDeltaValid.fill (0u);
        averagedDeltaValid.fill (0u);
        readoutDeltaValid.fill (0u);
        pendingDeltaValid.fill (0u);
    }
    pendingSnapshot = next;
    havePendingSnapshot = true;
    curveDirty = false;
    numericDirty = false;
    resumeCurve = false;
    const auto nowMs = receiptClock();
    lastCurvePresentationMs = nowMs;
    lastCurveUpdateMs = nowMs;
    lastNumericPresentationMs = nowMs;
    if (nextValid) { peakReadout.update (pendingPost, snapshot.min_hz, snapshot.max_hz, nowMs, pendingSnapshot.presentation_end_samples, lowScope ? float(snapshot.aperture_samples)/snapshot.sample_rate : 0.f); notePeak (nowMs); }
    else peakReadout.clear();
    repaint();
}

void SpectrumComponent::setBatch (const KirinSpectrumBatch& batch, uint64_t postContinuity, uint64_t deltaContinuity)
{
    KIRIN_FREQ_CADENCE(batchCalls);
    if (batch.count > KIRIN_SPECTRUM_BATCH_CAPACITY)
        return;
    if (! signalActive) { setSnapshot (batch.latest); return; }
    const bool latestValid = validSnapshot (batch.latest, absoluteObservation);
    // The FFI batch may carry POST-only history while this component is presenting exact delta.
    // That history is invalid for the current target, but its latest status is still factual and
    // must replace a previously active delta instead of being rejected with the batch.
    if (! latestValid || batch.count == 0u)
    {
        if ((latestValid || live_compare::isAuCycle (pairingLoopBlock))
            && validSnapshot (batch.latest, true)
            && acceptHistoryContinuities (postContinuity, latestValid && ! absoluteObservation ? deltaContinuity : 0u))
        {
            haveSnapshot = false; resumeCurve = false; markedContinuity = 0;
        }
        setSnapshot (batch.latest);
        return;
    }
    const auto continuity = absoluteObservation ? postContinuity : deltaContinuity;
    const bool knownPost = absoluteObservation && continuity != 0u;
    uint32_t firstInBatch = 0u;
    // A proven POST seek can leave a previous lap first in the rolling batch.
    // Recover its new suffix, not arbitrary out-of-order packets in one lap.
    if (knownPost)
        for (uint32_t index = 1u; index < batch.count; ++index)
            if (batch.frames[index].presentation_end_samples < batch.frames[index - 1u].presentation_end_samples)
                firstInBatch = index;
    // A later poll can still carry the same old prefix. It is eligible
    // only if its suffix starts at or before an already accepted endpoint.
    if (firstInBatch != 0u && continuity == spectrumContinuity
        && (! havePendingSnapshot || batch.frames[firstInBatch].presentation_end_samples
            > pendingSnapshot.presentation_end_samples)) return;
    for (uint32_t index = firstInBatch; index < batch.count; ++index)
    {
        const auto& frame = batch.frames[index];
        if (! validSnapshot (frame, absoluteObservation)
            || ! sameLayoutDefinition (frame, batch.latest)
            || (index > firstInBatch && (frame.presentation_end_samples < batch.frames[index - 1u].presentation_end_samples
                || (! knownPost && frame.presentation_end_samples == batch.frames[index - 1u].presentation_end_samples))))
        {
            return;
        }
    }
    if (batch.frames[batch.count - 1u].presentation_end_samples
        != batch.latest.presentation_end_samples)
    {
        return;
    }

    const bool pendingValid = havePendingSnapshot
                           && validSnapshot (pendingSnapshot, absoluteObservation);
    const bool definitionChanged = pendingValid
        && ! sameLayoutDefinition (pendingSnapshot, batch.latest);
    const bool presentationMovedBackwards = pendingValid
        && batch.latest.presentation_end_samples
            < pendingSnapshot.presentation_end_samples;
    // A new producer segment may have completely displaced the old segment in the recovery ring.
    const bool continuityChanged = continuity != spectrumContinuity;
    // A real relocation changes the producer identity; a same-segment older batch is stale.
    if (continuity != 0 && ! continuityChanged && ! definitionChanged && presentationMovedBackwards) return;
    if (resumeCurve && pendingValid && ! continuityChanged && ! definitionChanged
        && batch.latest.presentation_end_samples == pendingSnapshot.presentation_end_samples)
        return;
    const auto head = latestHistorySegment (batch, firstInBatch);
    const bool historyChanged = acceptHistoryContinuities (postContinuity, absoluteObservation ? 0u : deltaContinuity);
    uint32_t first = historyChanged ? head : firstInBatch;
    if (historyChanged || continuityChanged || ! pendingValid || definitionChanged || presentationMovedBackwards)
    {
        peakReadout.clear();
        if (historyChanged || continuityChanged) { haveSnapshot = false; resumeCurve = false; }
        KIRIN_FREQ_CADENCE(batchSeed);
        setSnapshot (batch.frames[first++]);
        spectrumContinuity = continuity;
        markedContinuity = 0; // Keep local MARK, retire its Watch receipt on a new segment.
        watchSegmentStart = batch.frames[head].presentation_end_samples;
    }
    for (uint32_t index = first; index < batch.count; ++index)
    {
        if (batch.frames[index].presentation_end_samples
            > pendingSnapshot.presentation_end_samples)
        {
            KIRIN_FREQ_CADENCE(batchForwarded);
            queueSnapshot (batch.frames[index], continuity);
        }
        else { KIRIN_FREQ_CADENCE(batchOldSkip); }
    }
    if (historyChanged || continuityChanged)
    {
        // Recover this measured segment first, then seed the drawing from the current segment.
        // History rejects this duplicate endpoint; a new identity still resets identical curves.
        peakReadout.clear();
        haveSnapshot = false;
        KIRIN_FREQ_CADENCE(batchReseed);
        setSnapshot (batch.latest);
        spectrumContinuity = continuity;
    }
}

void SpectrumComponent::queueSnapshot (const KirinSpectrumView& next, uint64_t continuity)
{
    KIRIN_FREQ_CADENCE(queueCalls);
    if (! signalActive) { setSnapshot (next); return; }
    if (havePendingSnapshot && continuity == spectrumContinuity
        && std::memcmp (&pendingSnapshot, &next, sizeof (next)) == 0)
    {
        KIRIN_FREQ_CADENCE(queueIdentical);
        return;
    }
    const bool previousValid = havePendingSnapshot
                            && validSnapshot (pendingSnapshot, absoluteObservation);
    const bool nextValid = validSnapshot (next, absoluteObservation);
    const bool layoutChanged = previousValid && nextValid
        && ! sameLayoutDefinition (pendingSnapshot, next);
    const bool identityChanged = continuity != spectrumContinuity;
    if (continuity != 0 && ! identityChanged && previousValid && nextValid && ! layoutChanged
        && next.presentation_end_samples < pendingSnapshot.presentation_end_samples) return;
    const bool clockBreak = previousValid && (identityChanged
        || next.presentation_end_samples <= pendingSnapshot.presentation_end_samples
        || (continuity == 0 && static_cast<uint64_t> (next.presentation_end_samples)
            - static_cast<uint64_t> (pendingSnapshot.presentation_end_samples) > next.sample_rate / 20u));
    if (! haveSnapshot || ! previousValid || ! nextValid || layoutChanged || clockBreak || resumeCurve)
    {
        if (identityChanged || layoutChanged || resumeCurve || next.presentation_end_samples <= pendingSnapshot.presentation_end_samples) peakReadout.clear();
        if (identityChanged || layoutChanged || clockBreak || ! previousValid || ! nextValid || resumeCurve)
        {
            markedContinuity = 0;
            watchSegmentStart = next.presentation_end_samples;
        }
        setSnapshot (next);
        spectrumContinuity = continuity;
        return;
    }

    if (next.has_data != 0)
        std::copy (std::begin (next.pre_dbfs), std::end (next.pre_dbfs), pendingPre.begin());
    else
        pendingPre.fill (0.0f);
    std::copy (std::begin (next.post_dbfs), std::end (next.post_dbfs), pendingPost.begin());
    const auto selected = spectrum_delta::select (next, shapeObservation, {});
    pendingDelta = selected.values;
    pendingDeltaValid = selected.valid;
    // A missing source frame breaks the average even when it falls between drawing ticks.
    for (size_t index = 0; index < averagedDeltaValid.size(); ++index)
        if (selected.valid[index] == 0u) averagedDeltaValid[index] = 0u;
    absoluteHistory.append (next);
    if (! absoluteObservation)
    {
        if (focusTrail == nullptr)
            focusTrail = std::make_unique<spectrum_focus::FocusTrailHistory>();
        focusTrail->append (next.presentation_end_samples, next.sample_rate,
                            pendingDelta, pendingDeltaValid, pendingTold());
    }
    pendingSnapshot = next;
    havePendingSnapshot = true;
    curveDirty = numericDirty = true;
    notePeak (receiptClock());
    if (next.channel_mode <= KIRIN_SPECTRUM_CHANNEL_SIDE)
        channelMode = next.channel_mode;
    if (next.channels == 1u || next.channels == 2u)
        inputChannels = next.channels;
}

void SpectrumComponent::clearSnapshot()
{
    psbMotion.clear(); backdrop.invalidate(); peakReadout.clear();
    absolutePsbAvailable = deltaPsbAvailable = false;
    psbStatus = KIRIN_SPECTRUM_WARMING_UP;
    snapshot = {};
    midSideSnapshot = {};
    midSideSnapshotValid = false;
    pendingSnapshot = {};
    displayedPre.fill (0.0f);
    displayedPost.fill (0.0f);
    displayedDelta.fill (0.0f);
    readoutPre.fill (0.0f);
    readoutPost.fill (0.0f);
    readoutDelta.fill (0.0f);
    pendingPre.fill (0.0f);
    pendingPost.fill (0.0f);
    pendingDelta.fill (0.0f);
    displayedDeltaValid.fill (0u);
    averagedDeltaValid.fill (0u);
    readoutDeltaValid.fill (0u);
    pendingDeltaValid.fill (0u);
    clearInteractionState();
    haveSnapshot = false;
    havePendingSnapshot = false;
    acceptedPostHistory = acceptedDeltaHistory = spectrumContinuity = 0;
    curveDirty = false;
    numericDirty = false;
    hoverNeedsRepaint = false;
    modeActionNotice.clear();
    modeActionNoticeUntilMs = 0.0;
    lastCurvePresentationMs = 0.0;
    lastCurveUpdateMs = 0.0;
    lastNumericPresentationMs = 0.0;
    guideOverlay = {};
    absoluteHistory.clear(); peakFall.clear();
    repaint();
}

void SpectrumComponent::clearInteractionState() noexcept
{
    interactionDefinition = {};
    markedDelta.fill (0.0f);
    markedDeltaValid.fill (0u);
    focusTrail.reset();
    peakReadout.clear();
    haveInteractionDefinition = false;
    haveMark = false; markedContinuity = 0;
    hoverNormalisedX = -1.0f;
    focusFrequencyHz = -1.0f;
}

void SpectrumComponent::presentationTick()
{
    presentationTickAt (juce::Time::getMillisecondCounterHiRes());
}

void SpectrumComponent::presentationTickAt (double nowMs)
{
    KIRIN_FREQ_CADENCE(tickCalls);
    const bool noticeExpired = modeActionNotice.isNotEmpty()
        && nowMs >= modeActionNoticeUntilMs;
    bool needsRepaint = hoverNeedsRepaint || noticeExpired;
    hoverNeedsRepaint = false;
    if (psbObservation && expirePsb (nowMs)) needsRepaint = true;
    if (psbObservation && psbMotion.advance (nowMs)) needsRepaint = true;
    if (curveDirty && havePendingSnapshot && nowMs > lastCurveUpdateMs)
    {
        KIRIN_FREQ_CADENCE(curveBranch);
        const auto elapsedMs = nowMs - lastCurveUpdateMs;
        snapshot = pendingSnapshot;
        const auto spatial = [&] (const auto& bins) { return spectrum_display::spatial (
            bins, snapshot.min_hz, snapshot.max_hz, displaySettings[display_settings::smooth]); };
        const auto pre = spatial (pendingPre), post = spatial (pendingPost);
        const auto delta = spectrum_display::spatial (pendingDelta, snapshot.min_hz, snapshot.max_hz,
            shapeObservation && displaySettings[display_settings::smooth] == 0 ? 1 : displaySettings[display_settings::smooth], &pendingDeltaValid);
        const auto averageMs = average == Average::live && lowScope ? 250.0
            : spectrum_average::milliseconds (average);
        spectrum_presentation::advanceAbsoluteCurve (displayedPre, pre, elapsedMs, averageMs, true, displaySettings.fallDbPerSecond());
        spectrum_presentation::advanceAbsoluteCurve (displayedPost, post, elapsedMs, averageMs, true, displaySettings.fallDbPerSecond());
        spectrum_presentation::advanceSignedDeltaCurve (
            displayedDelta, delta, averagedDeltaValid, pendingDeltaValid, elapsedMs, averageMs);
        displayedDeltaValid = pendingDeltaValid;
        lastCurveUpdateMs = lastCurvePresentationMs = nowMs;
        curveDirty = false;
        for (size_t i = 0; i < post.size(); ++i)
            curveDirty = curveDirty || std::abs (displayedPre[i] - pre[i]) > 0.001f
                || std::abs (displayedPost[i] - post[i]) > 0.001f
                || (pendingDeltaValid[i] && std::abs (displayedDelta[i] - delta[i]) > 0.001f);
        needsRepaint = true;
    }
    if (lowScope && havePendingSnapshot && currentSnapshotValid()
        && peakReadout.update (pendingPost, snapshot.min_hz, snapshot.max_hz, nowMs, pendingSnapshot.presentation_end_samples, lowScope ? float(snapshot.aperture_samples)/snapshot.sample_rate : 0.f)) needsRepaint = true;
    if (numericDirty && havePendingSnapshot
        && nowMs - lastNumericPresentationMs >= 1'000.0
            / (double) ui_contract::analysisNumericPresentationHz)
    {
        KIRIN_FREQ_CADENCE(numericBranch);
        const double intervalMs = 1'000.0
            / (double) ui_contract::analysisNumericPresentationHz;
        readoutPre = pendingPre;
        readoutPost = pendingPost;
        readoutDelta = pendingDelta;
        readoutDeltaValid = pendingDeltaValid;
        numericDirty = false;
        lastNumericPresentationMs = nowMs - lastNumericPresentationMs > 2.0 * intervalMs
                                  ? nowMs : lastNumericPresentationMs + intervalMs;
        needsRepaint = true;
    }
    if (noticeExpired) { modeActionNotice.clear(); modeActionNoticeUntilMs = 0.0; }
    // The slow PEAK line falls by time alone; once it rests on the line nothing is repainted.
    if (signalActive && peakFall.advance (displayedPost, nowMs) && absoluteObservation) needsRepaint = true;
    if (needsRepaint) { KIRIN_FREQ_CADENCE(tickRepaint); ++tickRepaints; repaint(); }
}

}
