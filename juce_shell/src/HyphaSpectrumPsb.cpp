#include "HyphaSpectrumComponent.h"
#include "HyphaHostAvailability.h"
#include "HyphaAnalysisUiText.h"
#include "HyphaKeyLight.h"
#include "HyphaPsbPainter.h"
#include "HyphaSpectrumChromePainter.h"
#include "HyphaSpectrumGeometry.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTextStyle.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace hypha
{
namespace
{
template <typename Source>
std::array<double, 20> copyPsb (const Source& source)
{
    std::array<double, 20> values {};
    std::copy (std::begin (source), std::end (source), values.begin());
    return values;
}

bool validAbsolutePsb (const std::array<double, 20>& values) noexcept
{
    const bool finiteShares = std::all_of (values.begin(), values.end(), [] (double value) {
        return std::isfinite (value) && value >= 0.0 && value <= 1.0;
    });
    const auto sum = std::accumulate (values.begin(), values.end(), 0.0);
    return finiteShares && sum > 0.98 && sum < 1.02;
}

bool validDeltaPsb (const std::array<double, 20>& values) noexcept
{
    const bool finiteShares = std::all_of (values.begin(), values.end(), [] (double value) {
        return std::isfinite (value) && std::abs (value) <= 1.0;
    });
    const auto sum = std::accumulate (values.begin(), values.end(), 0.0);
    return finiteShares && std::abs (sum) < 0.02;
}

bool samePsb (const std::array<double, 20>& left,
    const std::array<double, 20>& right) noexcept
{
    for (std::size_t index = 0; index < left.size(); ++index)
    {
        if (std::isnan (left[index]) && std::isnan (right[index])) continue;
        if (! std::isfinite (left[index]) || ! std::isfinite (right[index])
            || std::abs (left[index] - right[index]) > 0.0)
            return false;
    }
    return true;
}
}

void SpectrumComponent::setPsbSnapshot (const KirinPsbView& frame)
{
    setPsbSnapshotAt (frame, juce::Time::getMillisecondCounterHiRes());
}

bool SpectrumComponent::expirePsb (double nowMs)
{
    if (! psbMotion.expire (nowMs)) return false;
    absolutePsbAvailable = false;
    psbStatus = KIRIN_SPECTRUM_WARMING_UP;
    return true;
}

void SpectrumComponent::setPsbSnapshotAt (const KirinPsbView& frame, double nowMs)
{
    // A delayed worker response must not remove PsbMotion's stop fence.
    if (! signalActive && frame.has_data != 0u) return;
    if (psbMotion.waitForRun (frame, nowMs))
    {
        if (expirePsb (nowMs) && psbObservation) repaint();
        return;
    }
    const auto values = copyPsb (frame.shares);
    const auto nextAbsolute = frame.is_delta == 0 ? values : std::array<double, 20> {};
    const auto nextDelta = frame.is_delta != 0 ? values : std::array<double, 20> {};
    const bool ready = frame.status == KIRIN_SPECTRUM_ACTIVE && frame.has_data == 1
        && frame.is_delta <= 1 && frame.channels >= 1 && frame.channels <= 2
        && frame.sample_rate >= 8'000 && frame.sample_rate <= 384'000 && frame.sample_rate % 10 == 0
        && frame.aperture_samples == frame.sample_rate / 10
        && frame.presentation_end_samples > frame.state_epoch_samples
        && frame.presentation_end_samples % frame.aperture_samples == 0
        && frame.state_epoch_samples % frame.aperture_samples == 0;
    const bool validShares = frame.is_delta == 0 ? validAbsolutePsb (nextAbsolute) : validDeltaPsb (nextDelta);
    if (ready && validShares && psbMotion.olderThanLatest (frame)) return;
    const bool available = psbMotion.accept (frame, ready && validShares, nowMs);
    const bool nextAbsoluteAvailable = available && frame.is_delta == 0;
    const bool nextDeltaAvailable = available && frame.is_delta != 0;
    if (samePsb (absolutePsb, nextAbsolute) && samePsb (deltaPsb, nextDelta)
        && absolutePsbAvailable == nextAbsoluteAvailable
        && deltaPsbAvailable == nextDeltaAvailable && psbStatus == frame.status)
        return;
    absolutePsb = nextAbsolute;
    deltaPsb = nextDelta;
    absolutePsbAvailable = nextAbsoluteAvailable;
    deltaPsbAvailable = nextDeltaAvailable;
    psbStatus = frame.status;
    if (psbObservation) repaint();
}

bool SpectrumComponent::canSharePsbDelta() const noexcept
{
    return isShowing() && psbObservation && ! absoluteObservation
        && signalActive && deltaPsbAvailable && ! comparisonBlocked();
}

void SpectrumComponent::setSignalActive (bool active)
{
    if (signalActive == active) return;
    signalActive = active;
    frames.setEnabled (active && animationVisible);
    if (! active)
    {
        curveDirty = numericDirty = false; resumeCurve = true;
        psbMotion.stop();
        absolutePsbAvailable = deltaPsbAvailable = false;
    }
    // Stopped: the slow PEAK line keeps its values and its clock stands still until sound returns.
    if (active) peakFall.resume (juce::Time::getMillisecondCounterHiRes());
    else peakFall.pause (displayedPost, juce::Time::getMillisecondCounterHiRes());
    repaint();
}

juce::String SpectrumComponent::psbStatusText() const
{
    return ! absoluteObservation && comparisonStatus.isNotEmpty()
        ? comparisonStatus
        : host_availability::outputLatencyUnavailable (psbStatus) ? host_availability::outputLatencyText()
        : psbStatus == KIRIN_SPECTRUM_IN_USE ? analysis_ui::slotsInUseStatus (analysisOwnerNames)
        : psbStatus == KIRIN_SPECTRUM_NO_PAIR ? "PRE REQUIRED FOR DELTA"
        : ! signalActive ? "INACTIVE"
        : ! absoluteObservation && *pairing_loop_text::analysisStatus (psbStatus, pairingLoopBlock) != 0
            ? pairing_loop_text::analysisStatus (psbStatus, pairingLoopBlock)
        : psbStatus == KIRIN_SPECTRUM_UNAVAILABLE
            ? (absoluteObservation ? "No PSB. Play again" : "No PSB. Check PRE and play again") : "PSB WARMING";
}

void SpectrumComponent::paint (juce::Graphics& g)
{
    const key_light::Scope light (*this);
    if (psbObservation)
    {
        const auto& values = absoluteObservation ? absolutePsb : deltaPsb;
        psb_painter::paint (g, getLocalBounds().toFloat(), {
            values, signalActive && (absoluteObservation ? absolutePsbAvailable
                : deltaPsbAvailable && ! comparisonBlocked()),
            ! absoluteObservation, psbHoverBand, psbStatusText(), presentationContext, &psbMotion.shown, psbMotion.ceiling,
            signalActive && absoluteObservation && psbMotion.held() });
    }
    else
    {
        const spectrum_chrome::PaintState state {
            snapshot, displayedPre, displayedPost, displayedDelta, displayedDeltaValid,
            readoutPre, readoutPost, readoutDelta, readoutDeltaValid,
            markedDelta, markedToldValid,
            focusTrail.get(), modeActionNotice, comparisonStatus, analysisOwnerNames, guideOverlay,
            &absoluteHistory, displaySettings.slowPeak() ? peakFall.values() : absoluteHistory.peakHold(), absoluteObservation,
            midSideObservation, shapeObservation,
            haveSnapshot, signalActive && ! resumeCurve && currentSnapshotValid(),
            haveMark, hoverNormalisedX, focusFrequencyHz, channelMode, controlInputChannels(), signalActive,
            presentationContext, pairingLoopBlock,
            lowScope, average, displaySettings,
            &peakReadout.peaks, &backdrop, &spectrumPaths, resumeCurve
        };
        spectrum_chrome::paint (g, getLocalBounds().toFloat(), state);
    }
    psb_painter::paintSubviewToggle (g, getLocalBounds().toFloat(), psbObservation,
                                     presentationContext);
}
}
