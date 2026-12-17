#include "HyphaSpectrumComponent.h"

#include "HyphaAnalysisUiText.h"
#include "HyphaLanguage.h"
#include <algorithm>
#include <cmath>
#include "HyphaPsbPainter.h"
#include "HyphaSpectrumGeometry.h"

namespace hypha
{
namespace
{
    juce::String bandTrustText (const KirinSpectrumView& view, float normalisedX, bool shape)
    {
        if (view.has_data == 0 || view.status != KIRIN_SPECTRUM_ACTIVE) return {};
        const auto position = spectrum_geometry::bandPositionForNormalisedX (
            spectrum_geometry::clampToBandCentreRange (normalisedX));
        const auto first = static_cast<size_t> (std::floor (position));
        const auto second = std::min (first + 1u, static_cast<size_t> (KIRIN_SPECTRUM_BAND_COUNT - 1u));
        const auto classify = [&] (size_t bin)
        {
            return kirin_hypha_spectrum_band_trust (view.pre_dbfs[bin], view.post_dbfs[bin],
                                                     shape, view.shape_valid[bin] != 0u);
        };
        const auto trust = position - static_cast<float> (first) < 0.0001f
            ? classify (first) : std::min (classify (first), classify (second));
        const auto condition = trust == KIRIN_SPECTRUM_BAND_MISSING ? "Band signal too weak to show a difference"
            : trust == KIRIN_SPECTRUM_BAND_DAMPED ? "Band near the analysis floor; displayed difference is reduced"
                                                : "Band signal is above the display damping region";
        return i18n::tr (condition) + "\n" + i18n::tr ("Band levels: dBFS; difference: dB");
    }

    juce::Rectangle<float> legendBounds (
        juce::Rectangle<float> outer, float scale, int x, int width)
    {
        return { outer.getX()
                    + (float) (ui_contract::spectrumLegendAfterChannelModes + x) * scale,
                 outer.getY() + (float) ui_contract::spectrumLegendTop * scale,
                 (float) width * scale,
                 (float) ui_contract::spectrumLegendHeight * scale };
    }
}

void SpectrumComponent::mouseMove (const juce::MouseEvent& event)
{
    const auto bounds = getLocalBounds().toFloat();
    const float scale = spectrum_geometry::visualScaleFor (bounds);
    const auto outer = spectrum_geometry::plotBoundsFor (bounds);
    const auto plot = spectrum_geometry::dataPlotBoundsFor (
        bounds, ! absoluteObservation && focusFrequencyHz > 0.0f, displaySettings.rangeDb(), absoluteObservation);
    const auto position = event.position;
    juce::String tip;
    if (! absoluteObservation && pairingLoopBlock == live_compare::LoopPairingBlock::auCycle
        && plot.contains (position))
    {
        setTooltip ("PRE/POST timing is unverified during Cycle.");
        return;
    }

    if (spectrum_geometry::subviewBoundsFor (outer, scale).contains (position))
        tip = psbObservation ? "Return to Spectrum" : "Show perceptual spectral balance";
    if (psbObservation)
    {
        const int nextBand = psb_painter::bandAt (bounds, position, presentationContext);
        if (nextBand >= 0) tip = juce::String (nextBand * 1.2, 1) + "-"
            + juce::String ((nextBand + 1) * 1.2, 1) + " Bark / LR specific-loudness share";
        if (tip != getTooltip()) setTooltip (tip);
        if (psbHoverBand != nextBand) { psbHoverBand = nextBand; requestInteractionRepaint(); }
        return;
    }

    if (spectrum_geometry::lowBoundsFor (outer, scale).contains (position))
        tip = lowScope ? "Back to the full range"
                       : "LOW: 20-300 Hz with a longer window, so close bass notes separate";

    for (size_t index = 0; index < ui_contract::spectrumDisplayModeWidths.size(); ++index)
        if (spectrum_geometry::displayModeBoundsFor (index, outer, scale).contains (position))
            tip = index == KIRIN_SPECTRUM_SELECTION_MID_SIDE
                ? analysis_ui::midSideModeTooltip (absoluteObservation, controlInputChannels() == 2u)
                : analysis_ui::channelModeTooltip (static_cast<uint8_t> (index));

    if (! absoluteObservation && ! midSideObservation && tip.isEmpty())
    {
        const auto selector = spectrum_geometry::deltaModeBoundsFor (outer, scale);
        if (selector.contains (position))
            tip = position.x < selector.getCentreX()
                ? i18n::tr ("RAW: POST - PRE in dB; weak bands are reduced on screen")
                : i18n::tr ("SHAPE: same-window energy is normalized; bands without enough signal are blank");
    }

    const auto mark = spectrum_geometry::markBoundsFor (outer, scale);
    if (! absoluteObservation && tip.isEmpty()
        && focusFrequencyHz <= 0.0f && mark.contains (position))
        tip = analysis_ui::markTooltip (
            haveMark && spectrum_geometry::markClearBoundsFor (mark, scale).contains (position));

    const bool expanded = scale > 1.1f;
    if (tip.isEmpty() && focusFrequencyHz > 0.0f)
    {
        const auto readout = midSideObservation
            ? spectrum_geometry::midSideReadoutBoundsFor (outer, scale, expanded)
            : spectrum_geometry::readoutBoundsFor (outer, scale, expanded, true);
        if (readout.contains (position))
            tip = spectrum_geometry::focusClearBoundsFor (readout, scale).contains (position)
                    ? analysis_ui::focusTrailTooltip (true)
                    : focusFrequencyHz < snapshot.approximate_below_hz
                        ? analysis_ui::approximateFrequencyTooltip()
                        : analysis_ui::focusTrailTooltip (false);
        else if (! absoluteObservation
                 && spectrum_geometry::focusTrailBoundsFor (bounds).contains (position))
            tip = analysis_ui::focusTrailTooltip (false);
    }

    if (tip.isEmpty() && focusFrequencyHz <= 0.0f)
    {
        if (! absoluteObservation
            && legendBounds (outer, scale, ui_contract::spectrumDeltaLegendLabelX,
                          ui_contract::spectrumDeltaLegendLabelWidth).contains (position))
            tip = analysis_ui::deltaLegendTooltip();
        else if (! absoluteObservation
                 && legendBounds (outer, scale, ui_contract::spectrumPreLegendLabelX,
                               ui_contract::spectrumPreLegendLabelWidth).contains (position))
            tip = analysis_ui::preLegendTooltip();
        else if (legendBounds (outer, scale, ui_contract::spectrumPostLegendLabelX,
                               ui_contract::spectrumPostLegendLabelWidth).contains (position))
            tip = analysis_ui::postLegendTooltip();
    }

    const float controlsBottom = outer.getY()
        + (float) (ui_contract::spectrumChannelModeTop
                 + ui_contract::spectrumChannelModeHeight) * scale;
    const float next = plot.contains (position) && position.y >= controlsBottom
                         ? juce::jlimit (0.0f, 1.0f,
                                        (position.x - plot.getX()) / plot.getWidth())
                         : -1.0f;
    if (tip.isEmpty() && next >= 0.0f)
    {
        const float frequency = snapshot.min_hz > 0.0f && snapshot.max_hz > snapshot.min_hz
            ? spectrum_geometry::frequencyForProbeNormalisedX (
                next, snapshot.min_hz, snapshot.max_hz)
            : 0.0f;
        tip = frequency > 0.0f && frequency < snapshot.approximate_below_hz
                ? analysis_ui::approximateFrequencyTooltip()
                : midSideObservation ? analysis_ui::midSideSpectrumPlotTooltip()
                : absoluteObservation ? analysis_ui::absoluteSpectrumPlotTooltip (channelMode != KIRIN_SPECTRUM_CHANNEL_LR)
                                      : analysis_ui::spectrumPlotTooltip();
        if (! absoluteObservation && ! midSideObservation && currentSnapshotValid())
        {
            const auto detail = bandTrustText (snapshot, next, shapeObservation);
            if (detail.isNotEmpty()) tip = i18n::tr (tip) + "\n" + detail;
        }
    }
    if (tip != getTooltip())
        setTooltip (tip);
    if (! juce::approximatelyEqual (next, hoverNormalisedX))
    {
        hoverNormalisedX = next;
        requestInteractionRepaint();
    }
}

void SpectrumComponent::mouseExit (const juce::MouseEvent&)
{
    if (getTooltip().isNotEmpty())
        setTooltip ({});
    if (hoverNormalisedX >= 0.0f)
    {
        hoverNormalisedX = -1.0f;
        requestInteractionRepaint();
    }
    if (psbHoverBand >= 0) { psbHoverBand = -1; requestInteractionRepaint(); }
}
}
