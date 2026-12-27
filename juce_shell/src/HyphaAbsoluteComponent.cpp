#include "HyphaAbsoluteComponent.h"
#include "HyphaKeyLight.h"

#include "HyphaAnalysisUiText.h"
#include "HyphaAbsolutePainter.h"
#include "HyphaSpectrumGeometry.h"

#include <cmath>

namespace hypha
{
namespace
{
    bool validFrame (const KirinAbsoluteView& frame) noexcept
    {
        return frame.status == KIRIN_SPECTRUM_ACTIVE
            && frame.has_data != 0u
            && (frame.channels == 1u || frame.channels == 2u)
            && frame.sample_rate >= 8'000u
            && frame.sample_rate % 10u == 0u
            && frame.aperture_samples == frame.sample_rate / 10u
            && frame.generation != 0u
            && frame.state_epoch_samples
                % static_cast<int64_t> (frame.aperture_samples) == 0
            && frame.presentation_end_samples
                % static_cast<int64_t> (frame.aperture_samples) == 0
            && frame.presentation_end_samples > frame.state_epoch_samples
            // The chart's 0 LUFS top is a display scale, not a validity bound.
            && (std::isnan (frame.lufs_m) || std::isfinite (frame.lufs_m))
            && (std::isnan (frame.true_peak) || std::isfinite (frame.true_peak))
            && std::isfinite (frame.sharpness) && frame.sharpness >= 0.0;
    }

    bool sameScope (const KirinAbsoluteView& a, const KirinAbsoluteView& b) noexcept
    {
        return a.sample_rate == b.sample_rate && a.aperture_samples == b.aperture_samples
            && a.channels == b.channels && a.state_epoch_samples == b.state_epoch_samples
            && a.generation == b.generation;
    }
    bool validBatch (const KirinAbsoluteBatch& value) noexcept
    {
        if (value.count > KIRIN_ABSOLUTE_BATCH_CAPACITY)
            return false;
        if (value.count == 0u)
            return value.latest.has_data == 0u;
        if (! validFrame (value.latest))
            return false;
        const auto historySamples = static_cast<int64_t> (value.latest.sample_rate) * 6;
        for (uint32_t index = 0u; index < value.count; ++index)
        {
            const auto& frame = value.frames[index];
            if (! validFrame (frame)
                || frame.sample_rate != value.latest.sample_rate
                || frame.aperture_samples != value.latest.aperture_samples
                || frame.channels != value.latest.channels)
                return false;
            if (index > 0u
                && frame.presentation_end_samples
                    <= value.frames[index - 1u].presentation_end_samples)
                return false;
        }
        const auto& last = value.frames[value.count - 1u];
        const auto sameObservation = [] (double a, double b) noexcept {
            return (a == b && std::signbit (a) == std::signbit (b))
                || (std::isnan (a) && std::isnan (b));
        };
        // The FFI copies the last frame into latest. Both the graph and
        // its readout must therefore tell the same observation.
        return last.presentation_end_samples == value.latest.presentation_end_samples
            && sameScope (last, value.latest)
            && sameObservation (last.lufs_m, value.latest.lufs_m)
            && sameObservation (last.true_peak, value.latest.true_peak)
            && sameObservation (last.sharpness, value.latest.sharpness)
            && static_cast<std::uint64_t> (value.latest.presentation_end_samples)
                   - static_cast<std::uint64_t> (value.frames[0u].presentation_end_samples)
                <= static_cast<std::uint64_t> (historySamples);
    }
}

AbsoluteComponent::AbsoluteComponent()
{
    setInterceptsMouseClicks (true, false);
    setAccessible (false);
}

void AbsoluteComponent::setAnalysisOwnerNames (const juce::String& names)
{
    if (analysisOwnerNames == names)
        return;
    analysisOwnerNames = names;
    repaint();
}

void AbsoluteComponent::setSignalActive (bool active)
{
    if (signalActive == active) return;
    signalActive = active;
    if (! active)
    {
        if (! waitingForFresh)
            stopFence = havePendingBatch && pendingBatch.count > 0u ? pendingBatch.latest : KirinAbsoluteView {};
        waitingForFresh = true;
        haveNumericSnapshot = false;
    }
    repaint();
}

void AbsoluteComponent::setBatch (const KirinAbsoluteBatch& next)
{
    setBatchAt (next, juce::Time::getMillisecondCounterHiRes());
}

void AbsoluteComponent::presentationTickAt (double nowMs)
{
    if (warming.expire (nowMs) && haveNumericSnapshot)
    {
        haveNumericSnapshot = false;
        numericSnapshot = {};
        ++numericPresentationCount;
        repaint();
    }
}

void AbsoluteComponent::setBatchAt (const KirinAbsoluteBatch& next, double nowMs, bool completedBeforeCut)
{
    if (! validBatch (next))
        return;
    if (next.count == 0u && next.latest.status == KIRIN_SPECTRUM_WARMING_UP)
    {
        warming.observe (measuredRun, next.reserved, nowMs);
        presentationTickAt (nowMs);
        if (haveBatch && batch.count > 0u) return;
    }
    else if (next.count > 0u && (warming.rejects (next.reserved)
             || (warming.active && measuredRun == next.reserved
                 && measuredEnd == next.latest.presentation_end_samples)))
    {
        presentationTickAt (nowMs);
        return;
    }
    const bool same = ! waitingForFresh && havePendingBatch && pendingBatch.count > 0u
        && sameScope (pendingBatch.latest, next.latest);
    const auto order = next.count == 0u ? absolute_run::Order::continuing
        : absolute_run::compare (measuredRun, measuredEnd, next.reserved,
                                 next.latest.presentation_end_samples, same);
    if (order == absolute_run::Order::stale) return;
    const bool restarted = order == absolute_run::Order::restart;
    const bool resumed = waitingForFresh;
    if (waitingForFresh)
    {
        if (next.count == 0u)
        {
            if (! haveBatch || batch.latest.status != next.latest.status)
            {
                batch.latest.status = next.latest.status;
                haveBatch = true; // status exists even though there is no new measured frame
                repaint();
            }
            return;
        }
        const bool sameEnd = measuredRun != 0
            ? next.latest.presentation_end_samples == measuredEnd
            : validFrame (stopFence) && sameScope (stopFence, next.latest)
                && next.latest.presentation_end_samples == stopFence.presentation_end_samples;
        if (! signalActive || (! restarted && sameEnd)) return;
        waitingForFresh = false;
    }
    if (next.count > 0u || next.latest.status != KIRIN_SPECTRUM_WARMING_UP)
        warming = {};
    if (next.count > 0u)
    {
        measuredRun = next.reserved;
        measuredEnd = next.latest.presentation_end_samples;
    }
    const bool firstPresentation = ! havePendingBatch || resumed || restarted || completedBeforeCut;
    const bool definitionChanged = havePendingBatch
        && pendingBatch.count > 0u && next.count > 0u && ! sameScope (pendingBatch.latest, next.latest);
    const bool hadNumericSnapshot = haveNumericSnapshot;
    pendingBatch = next;
    havePendingBatch = true;
    bool needsRepaint = firstPresentation || definitionChanged;
    if (firstPresentation || definitionChanged
        || nowMs - lastCurvePresentationMs >= 100.0)
    {
        batch = pendingBatch;
        haveBatch = true;
        lastCurvePresentationMs = nowMs;
        ++curvePresentationCount;
        needsRepaint = true;
    }
    if (next.count == 0u)
    {
        numericSnapshot = {};
        haveNumericSnapshot = false;
        lastNumericPresentationMs = nowMs;
        if (hadNumericSnapshot)
            ++numericPresentationCount;
        needsRepaint = needsRepaint || hadNumericSnapshot;
    }
    else if (completedBeforeCut || restarted || definitionChanged || ! haveNumericSnapshot
             || nowMs - lastNumericPresentationMs >= 500.0)
    {
        numericSnapshot = next.latest;
        haveNumericSnapshot = true;
        lastNumericPresentationMs = nowMs;
        ++numericPresentationCount;
        needsRepaint = true;
    }
    if (needsRepaint)
        repaint();
}

void AbsoluteComponent::clearSnapshot()
{
    // Clearing for a page or mode switch must not reopen input while the host is stopped.
    waitingForFresh = waitingForFresh || ! signalActive;
    warming = {};
    batch = {};
    pendingBatch = {};
    // A page clear while stopped must preserve the serial of the stop fence.
    if (! waitingForFresh)
    {
        measuredRun = 0;
        measuredEnd = 0;
    }
    numericSnapshot = {};
    haveBatch = false;
    havePendingBatch = false;
    haveNumericSnapshot = false;
    lastCurvePresentationMs = 0.0;
    lastNumericPresentationMs = 0.0;
    curvePresentationCount = 0u;
    numericPresentationCount = 0u;
    repaint();
}

void AbsoluteComponent::mouseMove (const juce::MouseEvent& event)
{
    if (sharpnessOnly)
    {
        const auto tip = analysis_ui::liveMetricTooltip (2u);
        if (tip != getTooltip()) setTooltip (tip);
        return;
    }
    const auto bounds = getLocalBounds().toFloat();
    const float scale = spectrum_geometry::visualScaleFor (bounds);
    auto outer = bounds
        .withTrimmedLeft ((float) ui_contract::spectrumPlotLeftInset * scale)
        .withTrimmedRight ((float) ui_contract::spectrumPlotRightInset * scale)
        .withTrimmedTop (ui_contract::absolutePlotTopInset * scale)
        .withTrimmedBottom (ui_contract::absolutePlotBottomInset * scale);
    const auto header = outer.removeFromTop ((scale > 1.1f ? 23.0f : 17.0f) * scale);
    juce::String tip = analysis_ui::liveOverviewTooltip();
    if (header.contains (event.position))
    {
        const auto index = static_cast<size_t> (juce::jlimit (
            0, 2, static_cast<int> (
                (event.position.x - header.getX()) * 3.0f / header.getWidth())));
        tip = analysis_ui::liveMetricTooltip (index);
    }
    if (tip != getTooltip())
        setTooltip (tip);
}

void AbsoluteComponent::mouseExit (const juce::MouseEvent&)
{
    if (getTooltip().isNotEmpty())
        setTooltip ({});
}

const KirinAbsoluteView* AbsoluteComponent::displayedSharp() const noexcept
{
    return haveNumericSnapshot && signalActive && ! waitingForFresh
        ? &numericSnapshot : nullptr;
}

void AbsoluteComponent::paint (juce::Graphics& g)
{
    const key_light::Scope light (*this);
    absolute_painter::paint (g, getLocalBounds().toFloat(), {
        batch, numericSnapshot, analysisOwnerNames, haveBatch,
        displayedSharp() != nullptr, signalActive, sharpnessOnly, presentationContext, waitingForFresh, warming.held && batch.count > 0u
    });
}
}
