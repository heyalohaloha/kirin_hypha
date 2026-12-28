#include "HyphaDisplayNumber.h"
#include "HyphaSpectrumWeakBands.h"
#include "HyphaSpectrumChromePainter.h"
#include "kirin_hypha_spectrum_view_ffi.h"
#include "HyphaSpectrumPhaseProfile.h"
#include "HyphaPlayFirstHint.h"
#include "HyphaSpectrumPostBody.h"
#include "HyphaSpectrumPeakTags.h"
#include "HyphaSpectrumProbePainter.h"

#include "HyphaSpectrumGeometry.h"
#include "HyphaSpectrumMagnitudeChrome.h"
#include "HyphaSpectrumAxisPainter.h"
#include "HyphaAnalysisUiText.h"
#include "HyphaSpectrumFocusTrailPainter.h"
#include "HyphaSpectrumDeltaModePainter.h"
#include "HyphaSpectrumTerrain.h"
#include "HyphaSpectrumCornerKey.h"
#include "HyphaStoppedHistory.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaSpectrumUiContract.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace hypha::spectrum_chrome
{
juce::String frequencyReadoutText (float hz, float approximateBelowHz)
{
    const juce::String prefix = hz < approximateBelowHz ? "~" : "";
    if (hz < 1'000.0f)
        return prefix + juce::String (juce::roundToInt (hz)) + " Hz";
    const int decimals = hz < 10'000.0f ? 2 : 1;
    return prefix + juce::String (hz / 1'000.0f, decimals) + " kHz";
}

juce::String frequencyAndNoteText (float hz, float approximateBelowHz)
{
    const auto text = frequencyReadoutText (hz, approximateBelowHz);
    if (hz < approximateBelowHz || hz >= 1'000.0f)
        return text;
    return text + " " + juce::String (spectrum_peaks::noteName (hz));
}

namespace
{
    const char* channelModeText (uint8_t mode) noexcept
    {
        if (mode == KIRIN_SPECTRUM_SELECTION_MID_SIDE) return "M/S";
        if (mode == KIRIN_SPECTRUM_CHANNEL_MID) return "MID";
        if (mode == KIRIN_SPECTRUM_CHANNEL_SIDE) return "SIDE";
        return "LR";
    }

    juce::String statusText (uint8_t status, const juce::String& analysisOwnerNames,
                             live_compare::LoopPairingBlock loopBlock, bool absoluteObservation)
    {
        if (status == KIRIN_SPECTRUM_NO_PAIR)
            return absoluteObservation ? juce::String ("ANALYSIS DATA UNAVAILABLE") : juce::String ("Select PRE");
        if (status == KIRIN_SPECTRUM_UNAVAILABLE
            && live_compare::isAuCycle (loopBlock))
            return pairing_loop_text::status (loopBlock);
        if (*pairing_loop_text::analysisStatus (status, loopBlock) != 0)
            return pairing_loop_text::analysisStatus (status, loopBlock);
        if (status == KIRIN_SPECTRUM_WARMING_UP) return "PREPARING ANALYSIS";
        if (status == KIRIN_SPECTRUM_UNAVAILABLE)
            return absoluteObservation ? juce::String ("ANALYSIS DATA UNAVAILABLE") : analysis_ui::cannotCompareStatus();
        if (status == KIRIN_SPECTRUM_IN_USE)
            return analysis_ui::slotsInUseStatus (analysisOwnerNames);
        return {};
    }
    void paintModeAndLegend (juce::Graphics& g,
                             juce::Rectangle<float> outerPlot,
                             float scale,
                             float reservedReadoutWidth,
                             bool expandedReadout,
                             bool showProbe,
                             const PaintState& state)
    {
        const auto scaled = [scale] (float value) { return value * scale; };
        const auto scaledInt = [scale] (int value) {
            return juce::roundToInt ((float) value * scale);
        };
        g.setFont (monoFont (state.presentation, typography::TextRole::navigation,
                             typography::Composition::visualization));
        juce::ignoreUnused (reservedReadoutWidth, expandedReadout);
        const bool viewOnly = spectrum_geometry::viewOnly (scale);
        const auto slope = hypha::display_number::fixedAscii (state.settings.tiltDb(), 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
        const bool tilted = state.absoluteObservation && state.settings.tiltDb() > 0;
        for (size_t index = 0; index < ui_contract::spectrumDisplayModeWidths.size() && ! viewOnly; ++index)
        {
            const auto mode = static_cast<uint8_t> (index);
            const auto segment = spectrum_geometry::displayModeBoundsFor (
                index, outerPlot, scale);
            const bool selected = mode == state.channelMode;
            const bool unavailable = (mode == KIRIN_SPECTRUM_CHANNEL_SIDE
                                   && state.inputChannels != 2u)
                || (mode == KIRIN_SPECTRUM_SELECTION_MID_SIDE
                    && (! state.absoluteObservation || state.inputChannels != 2u));
            if (selected)
            {
                // Only the chosen mode is a raised plate. Its static bevel is cached by the
                // shared material and catches the same scoped key light as the observation.
                const auto radius = scaled (3.0f);
                surface_material::paintControl (g, segment, false, false, true,
                                                 COL_SPECTRUM_DELTA_BR, radius);
                g.setColour (COL_SPECTRUM_DELTA_BR.withAlpha (0.58f));
                g.drawRoundedRectangle (segment.reduced (0.35f), radius, scaled (0.65f));
            }
            g.setColour (unavailable ? COL_MUTED.withAlpha (0.30f)
                                     : selected ? COL_SPECTRUM_DELTA_BR.withAlpha (0.98f)
                                                : COL_TEXT_SECONDARY);
            text_style::drawText (g, channelModeText (mode), segment.toNearestInt(),
                        juce::Justification::centred);
        }
        if (const auto low = spectrum_geometry::lowBoundsFor (outerPlot, scale); ! low.isEmpty())
        {
            if (state.lowScope)
            {
                const auto radius = scaled (3.0f);
                surface_material::paintControl (g, low, false, false, true,
                                                 COL_SPECTRUM_DELTA_BR, radius);
                g.setColour (COL_SPECTRUM_DELTA_BR.withAlpha (0.58f));
                g.drawRoundedRectangle (low.reduced (0.35f), radius, scaled (0.65f));
            }
            g.setColour (state.lowScope ? COL_SPECTRUM_DELTA_BR.withAlpha (0.98f)
                                        : COL_TEXT_SECONDARY);
            text_style::drawText (g, "LOW", low.toNearestInt(), juce::Justification::centred);
        }
        if (! viewOnly && ! state.absoluteObservation && ! state.midSideObservation)
            spectrum_delta_mode::paint (g, outerPlot, scale, state.shapeObservation,
                                        state.presentation);
        if (showProbe)
            return;

        const int legendOffset = 0;
        // At 100% the legend sits inside the plot's top edge, where the rows used to be.
        const float legendTop = outerPlot.getY() + scaled (viewOnly ? 2.0f : 17.0f);
        const auto textArea = viewOnly || state.absoluteObservation || state.midSideObservation
            ? outerPlot : outerPlot.withTrimmedRight (
                scaled ((float) ui_contract::spectrumDeltaModeWidth + 2.0f));
        if (viewOnly)
        {
            // A state chosen at a larger size is named, not operated: MID, SIDE, SHAPE, a held MARK.
            const auto chosen = juce::String (state.channelMode == KIRIN_SPECTRUM_CHANNEL_MID ? "MID"
                                            : state.channelMode == KIRIN_SPECTRUM_CHANNEL_SIDE ? "SIDE" : "")
                              + (state.lowScope ? "  LOW" : "")
                              + (tilted ? "  " + slope + "/oct" : "")
                              + (state.shapeObservation && ! state.absoluteObservation ? "  SHAPE" : "")
                              + (state.haveMark && ! state.absoluteObservation ? "  MARK" : "");
            const auto averageLabel = state.average == spectrum_average::Choice::live ? juce::String()
                : juce::String ("AVG ") + spectrum_average::label (state.average);
            g.setFont (monoFont (state.presentation, typography::TextRole::legend,
                                 typography::Composition::visualization));
            g.setColour (COL_TEXT_SECONDARY);
            auto chosenArea = outerPlot.withTop (legendTop).withHeight (
                scaled ((float) ui_contract::spectrumLegendHeight)).reduced (scaled (4.0f), 0.0f);
            // Absolute MID/SIDE also paints the history clock at the plot's top right.
            if (state.absoluteObservation && ! state.midSideObservation
                && state.channelMode != KIRIN_SPECTRUM_CHANNEL_LR)
                chosenArea.setRight (outerPlot.getRight() - spectrum_geometry::historyClockWidth - scaled (4.0f));
            text_style::drawText (g, (chosen + "  " + averageLabel).trim(),
                                 chosenArea.toNearestInt(), juce::Justification::centredRight);
        }
        g.setFont (monoFont (state.presentation, typography::TextRole::legend,
                             typography::Composition::visualization));
        // 2 段目の左は AVG の釦。比べられない時の断りは、図の中の凡例の下に出す。
        const float noteTop = state.absoluteObservation ? legendTop : outerPlot.getY() + scaled (47.0f);
        if (state.actionNotice.isNotEmpty())
        {
            g.setColour (COL_TEXT_TERTIARY);
            text_style::drawText (g, state.actionNotice,
                        textArea.withTop (noteTop).withHeight (
                            scaled ((float) ui_contract::spectrumLegendHeight)).toNearestInt(),
                        juce::Justification::centredLeft);
            return;
        }
        if (! state.absoluteObservation && state.comparisonStatus.isNotEmpty())
        {
            g.setColour (COL_TEXT_SECONDARY);
            text_style::drawEllipsized (
                g, state.comparisonStatus,
                textArea.withTop (noteTop).withHeight (
                    scaled ((float) ui_contract::spectrumLegendHeight)).toNearestInt(),
                juce::Justification::centredLeft);
            return;
        }
        if (state.shapeObservation && state.snapshotValid
            && std::none_of (state.deltaValid.begin(), state.deltaValid.end(),
                             [] (uint8_t valid) { return valid != 0u; }))
        {
            g.setColour (COL_TEXT_TERTIARY);
            text_style::drawText (g, juce::String (juce::CharPointer_UTF8 ("SHAPE \xE2\x80\x94 LOW ENERGY")),
                        textArea.withTop (noteTop).withHeight (
                            scaled ((float) ui_contract::spectrumLegendHeight)).toNearestInt(),
                        juce::Justification::centredLeft);
            return;
        }
        if (state.midSideObservation)
        {
            g.setColour (COL_SPECTRUM_MID.withAlpha (0.98f));
            // 図の枠に字が触れないように、ほかの表示の角の名と同じだけ内側へ置く。
            const auto legendLeft = outerPlot.getX() + 7.0f;
            for (const auto offset : { 0.0f, 42.0f })
                spectrum_corner_key::backing (g, { legendLeft + scaled (offset) - 3.0f, legendTop,
                            scaled (offset > 0.0f ? 36.0f : 30.0f), scaled ((float) ui_contract::spectrumLegendHeight) }, state.presentation);
            g.setColour (COL_SPECTRUM_MID.withAlpha (0.98f));
            text_style::drawText (g, "MID", juce::Rectangle<float> { legendLeft, legendTop,
                        scaled (36.0f), scaled ((float) ui_contract::spectrumLegendHeight) }
                        .toNearestInt(), juce::Justification::centredLeft);
            g.setColour (COL_SPECTRUM_SIDE.withAlpha (0.98f));
            text_style::drawText (g, "SIDE", juce::Rectangle<float> { legendLeft + scaled (42.0f),
                        legendTop, scaled (42.0f),
                        scaled ((float) ui_contract::spectrumLegendHeight) }.toNearestInt(),
                        juce::Justification::centredLeft);
            if (! viewOnly && tilted)
            {
                g.setColour (COL_TEXT_SECONDARY);
                text_style::drawText (g, "TILT " + slope,
                    outerPlot.withTrimmedLeft (scaled (92.0f) + 7.0f).withY (legendTop)
                        .withHeight (scaled (ui_contract::spectrumLegendHeight)).toNearestInt(), juce::Justification::centredLeft);
            }
            return;
        }
        if (state.absoluteObservation && viewOnly)
            return; // POST is named by the target button beside the domain cycle.
        if (state.absoluteObservation)
        {
            // 単位・窓の長さ・peak hold の名は指の説明へ。利用者が変えた値（傾き）だけ残す。
            if (! tilted) return;
            g.setColour (COL_TEXT_SECONDARY);
            text_style::drawText (g, "TILT " + slope,
                outerPlot.withY (legendTop).withHeight (scaled ((float) ui_contract::spectrumLegendHeight)).toNearestInt(),
                juce::Justification::centredLeft);
            return;
        }
        if (viewOnly)
            return;

        // The confidence projection can flatten RAW or leave SHAPE gaps. Name that
        // condition beside the legend when there is room, never as a measured zero.
        if (state.snapshotValid && ! state.absoluteObservation && ! state.midSideObservation)
        {
            bool weak = false;
            for (size_t i = 0; i < state.readoutDeltaValid.size() && ! weak; ++i)
                weak = kirin_hypha_spectrum_band_trust (state.readoutPre[i], state.readoutPost[i],
                    state.shapeObservation, state.readoutDeltaValid[i] != 0u) != KIRIN_SPECTRUM_BAND_SUFFICIENT;
            const auto note = juce::String ("Weak or missing bands");
            const auto room = textArea.withTop (legendTop).withHeight (scaled ((float) ui_contract::spectrumLegendHeight))
                .withTrimmedLeft (scaled ((float) (ui_contract::spectrumPostLegendLabelX + ui_contract::spectrumPostLegendLabelWidth + 6)));
            const bool some = spectrum_painter::anyBand (spectrum_painter::toldBands (state.readoutPre,
                state.readoutPost, state.readoutDeltaValid, state.shapeObservation, state.readoutDeltaValid));
            if (weak && some && text_style::shownWidth (g.getCurrentFont(), note) <= room.getWidth())
                text_style::drawText (g, note, room.toNearestInt(), juce::Justification::centredLeft);
        }
        const auto mark = spectrum_geometry::markBoundsFor (outerPlot, scale);
        surface_material::paintControl (g, mark, false, false, state.haveMark,
                                         state.haveMark ? COL_FLORA_BR : COL_FLORA, scaled (3.0f));
        g.setColour ((state.haveMark ? COL_FLORA_BR : COL_FLORA).withAlpha (
            state.haveMark ? ui_contract::spectrumMarkButtonActiveBorderAlpha
                           : ui_contract::spectrumMarkButtonInactiveBorderAlpha));
        g.drawRoundedRectangle (mark, scaled (3.0f), scaled (0.75f));
        g.setFont (monoFont (state.presentation, typography::TextRole::action,
                             typography::Composition::visualization));
        g.setColour (state.snapshotValid ? COL_TEXT_SECONDARY : COL_MUTED.withAlpha (0.34f));
        auto labelBounds = mark;
        if (state.haveMark)
            labelBounds.removeFromRight (scaled ((float) ui_contract::spectrumMarkClearWidth));
        text_style::drawText (g, "MARK", labelBounds.toNearestInt(), juce::Justification::centred);
        if (state.haveMark)
        {
            const auto clear = spectrum_geometry::markClearBoundsFor (mark, scale);
            g.setColour (COL_TEXT_SECONDARY.withAlpha (0.45f));
            g.drawLine (clear.getX(), clear.getY()+scaled (2.0f), clear.getX(), clear.getBottom()-scaled (2.0f));
            g.setColour (COL_NORMAL);
            text_style::drawText (g, juce::CharPointer_UTF8 ("×"), clear.toNearestInt(),
                                  juce::Justification::centred);
        }
    }
}

namespace
{
    // The three highest notes of the POST curve, named where they stand. The readout arrays move
    // at the numeric rate, so a tag can be read before it changes.
    void paintPeakTags (juce::Graphics& g,
                        juce::Rectangle<float> plot,
                        float scale,
                        const spectrum_peaks::Peaks& peaks,
                        const spectrum_painter::SpectrumBins& drawn,
                        float minimumHz,
                        float maximumHz,
                        presentation::Context presentation, float range)
    {
        g.setFont (monoFont (presentation, typography::TextRole::legend,
                             typography::Composition::visualization));
        spectrum_peaks::paintTags (
            g, plot, scale, peaks,
            [&] (float frequency)
            { return spectrum_geometry::xForFrequency (frequency, minimumHz, maximumHz, plot); },
            [&] (const spectrum_peaks::Peak& peak)
            {
                // The numbers change slowly enough to read. The tag follows the curve meanwhile.
                const auto position = spectrum_geometry::bandPositionForNormalisedX (
                    spectrum_geometry::normalisedXForFrequency (peak.hz, minimumHz, maximumHz));
                const auto band = static_cast<size_t> (std::ceil (position));
                return spectrum_painter::yForMagnitude (drawn[std::min (band, drawn.size() - 1)], plot, range);
            },
            [] (const spectrum_peaks::Peak& peak)
            {
                return juce::String (spectrum_peaks::noteName (peak.hz)) + " "
                    + juce::String (juce::roundToInt (peak.hz)) + " "
                    + hypha::display_number::fixedAscii (peak.level, 1);
            });
    }
}

void paint (juce::Graphics& g,
            juce::Rectangle<float> bounds,
            const PaintState& state)
{
    KIRIN_FREQ_SCOPE(profileChrome, paint_chrome);
    const float scale = spectrum_geometry::visualScaleFor (bounds);
    const auto outerPlot = spectrum_geometry::plotBoundsFor (bounds);
    const bool focusLocked = ! state.absoluteObservation && state.focusFrequencyHz > 0.0f;
    const auto plot = spectrum_geometry::dataPlotBoundsFor (bounds, focusLocked, state.settings.rangeDb(), state.absoluteObservation);
    // LOW keeps its own axis while it waits for a frame.
    const bool lowWithoutFrame = state.lowScope && ! state.snapshotValid;
    const float minimumHz = lowWithoutFrame ? spectrum_scope::lowMinimumHz
                          : state.haveSnapshot && state.snapshot.min_hz > 0.0f
                          ? state.snapshot.min_hz : 10.0f;
    const float maximumHz = lowWithoutFrame ? spectrum_scope::lowMaximumHz
                          : state.haveSnapshot && state.snapshot.max_hz > minimumHz
                          ? state.snapshot.max_hz : 22'000.0f;
    const float probeNormalisedX = state.snapshotValid && state.hoverNormalisedX >= 0.0f
        ? spectrum_geometry::clampToBandCentreRange (state.hoverNormalisedX)
        : state.snapshotValid && state.focusFrequencyHz > 0.0f
            ? spectrum_geometry::clampToBandCentreRange (spectrum_geometry::normalisedXForFrequency (state.focusFrequencyHz, minimumHz, maximumHz))
            : -1.0f;
    const float focusNormalisedX = state.snapshotValid && state.focusFrequencyHz > 0.0f
        ? spectrum_geometry::clampToBandCentreRange (spectrum_geometry::normalisedXForFrequency (state.focusFrequencyHz, minimumHz, maximumHz))
        : -1.0f;

    auto pre = state.pre, post = state.post, hold = state.absolutePeakHold;
    const auto range = state.settings.rangeDb(), brightness = state.settings.brightness();
    if (state.absoluteObservation && state.settings.tiltDb() != 0)
        for (size_t band = 0; band < post.size(); ++band)
        {
            const auto tilt = spectrum_display::tiltAt (band, minimumHz, maximumHz, state.settings.tiltDb());
            pre[band] += tilt; post[band] += tilt; hold[band] += tilt;
        }
    KIRIN_FREQ_CALL(well_material_cache_and_draw, surface_material::paintObservationWell (g, plot));
    KIRIN_FREQ_CALL(axes_and_labels, spectrum_axes::paintAxes (g, plot, scale, minimumHz, maximumHz,
                              state.absoluteObservation, state.presentation, range));
    const bool expandedReadout = scale > 1.1f && probeNormalisedX >= 0.0f;
    const float reservedReadoutWidth = probeNormalisedX >= 0.0f
        ? (float) (scale > 1.1f ? ui_contract::spectrumExpandedReadoutWidth
                               : state.focusFrequencyHz > 0.0f
                                   ? ui_contract::spectrumFocusReadoutWidth
                                   : ui_contract::spectrumHoverReadoutWidth) * scale
        : 0.0f;
    KIRIN_FREQ_CALL(legend_and_actions, paintModeAndLegend (g, outerPlot, scale, reservedReadoutWidth,
                        expandedReadout, probeNormalisedX >= 0.0f, state));

    if (! state.snapshotValid)
    {
        // While the difference cannot be shown, no line stands behind the words: a POST level curve
        // in this picture reads as the difference. POST itself is shown by the POST target.
        // Stopped: the six seconds already measured stay, dimmed, under the status.
        const bool held = ! state.signalActive || state.waitingForResume;
        if (state.channelMode != KIRIN_SPECTRUM_CHANNEL_LR
            && state.absoluteObservation && ! state.midSideObservation && held
            && state.absoluteHistory != nullptr && ! state.absoluteHistory->empty())
            stopped_history::paintDimmed (g, [&] {
                spectrum_painter::paintAbsoluteHistory (g, plot, *state.absoluteHistory, state.backdrop, state.settings, minimumHz, maximumHz); });
        // Stopped with PEAK SLOW: the held line stays in the picture (its clock stands still).
        if (state.absoluteObservation && ! state.midSideObservation && held && state.haveSnapshot && state.settings.slowPeak())
            spectrum_painter::post_body::stoppedPeak (g, plot, hold, range, scale, brightness, state.paths);
        const auto status = ! state.absoluteObservation && state.comparisonStatus.isNotEmpty()
                            ? state.comparisonStatus
                            : ! state.signalActive ? juce::String ("INACTIVE")
                            : state.waitingForResume && state.snapshot.status == KIRIN_SPECTRUM_ACTIVE
                                ? juce::String ("PREPARING ANALYSIS")
                            : ! state.absoluteObservation && ! state.haveSnapshot
                                && state.pairingLoopBlock != live_compare::LoopPairingBlock::none
                                ? juce::String (pairing_loop_text::status (state.pairingLoopBlock)) : state.haveSnapshot
                            ? statusText (state.snapshot.status, state.analysisOwnerNames,
                                state.absoluteObservation ? live_compare::LoopPairingBlock::none : state.pairingLoopBlock, state.absoluteObservation)
                                             : juce::String ("PREPARING ANALYSIS");
        // A loop shorter than the LOW window never fills it, so the wait names what it needs.
        const bool waiting = status == "PREPARING ANALYSIS" || status == "WARMING UP";
        const juce::String text = state.lowScope && waiting
            ? juce::String ("LOW NEEDS 0.4 SEC OF UNBROKEN AUDIO") : status;
        if (! state.midSideObservation)
            spectrum_corner_key::paint (g, plot, ! state.absoluteObservation, false, state.presentation, true);
        // まだ一度も音を受けていない（止めた後の「INACTIVE」は今のまま）。
        if (text == "INACTIVE" && state.absoluteObservation && ! state.haveSnapshot
            && (state.absoluteHistory == nullptr || state.absoluteHistory->empty()))
            play_first::frequency (g, plot.toNearestInt(), state.presentation);
        else if (text.isNotEmpty())
        {
            g.setFont (monoFont (state.presentation, typography::TextRole::status,
                                 typography::Composition::visualization));
            g.setColour (COL_TEXT_TERTIARY);
            text_style::draw (g, text, plot.toNearestInt(), state.presentation,
                              typography::TextRole::status, juce::Justification::centred,
                              2, typography::Composition::visualization);
        }
        return;
    }

    if (state.guideOverlay.visible())
        KIRIN_FREQ_CALL(guide_overlay, guide_frequency::paint (g, plot, scale, state.guideOverlay,
                                minimumHz, maximumHz));
    // The analysis note goes beside AVG, above the plot; only a view without that row keeps it inside.
    const auto average = spectrum_geometry::averageBoundsFor (outerPlot, scale, state.absoluteObservation);
    const auto noteRow = average.isEmpty() ? juce::Rectangle<float>()
        : average.withLeft (average.getRight() + 8.0f * scale).withRight (outerPlot.getRight() - 4.0f);
    const auto noteBacking = state.midSideObservation ? juce::Rectangle<int>{}
        : spectrum_terrain::paintInstrumentNotes (g, plot, state.snapshot, ! state.absoluteObservation,
                                                   state.presentation, state.shapeObservation, true, noteRow);
    {
        juce::Graphics::ScopedSaveState clip (g);
        if (! noteBacking.isEmpty()) g.excludeClipRegion (noteBacking);
        if (state.midSideObservation)
            KIRIN_FREQ_CALL(mid_side_curves, spectrum_painter::paintMidSide (g, plot, scale, pre, post, range, brightness, state.paths));
        else if (state.absoluteObservation && state.absoluteHistory != nullptr)
            KIRIN_FREQ_CALL(absolute_curves, spectrum_painter::paintAbsolute (g, plot, scale, post,
                                             hold,
                                             *state.absoluteHistory, state.presentation,
                                             state.channelMode != KIRIN_SPECTRUM_CHANNEL_LR, state.settings, state.backdrop, minimumHz, maximumHz, state.paths));
        else
        {
            spectrum_painter::paintWeakBands (g, plot, state.readoutPre, state.readoutPost, state.readoutDeltaValid,
                [&state] (float a, float b, bool ok) { return kirin_hypha_spectrum_band_trust (a, b,
                    state.shapeObservation, ok) == KIRIN_SPECTRUM_BAND_SUFFICIENT; });
            const auto told = spectrum_painter::toldBands (state.readoutPre, state.readoutPost,
                state.readoutDeltaValid, state.shapeObservation, state.deltaValid);
            KIRIN_FREQ_CALL(paired_curves, spectrum_painter::paintCurves (g, plot, scale, state.pre, state.post,
                                           state.delta, told,
                                           state.haveMark ? &state.mark : nullptr,
                                           state.haveMark ? &state.markValid : nullptr, range, brightness, state.settings.richFill(), state.paths));
            // 下の細い線（PRE・POST の dBFS）の目盛は右の端に置く。中ほどは 0 dB の線に重なるので上下の 2 つ。
            if (! spectrum_geometry::viewOnly (scale) && state.comparisonStatus.isEmpty())
            {
                g.setFont (monoFont (state.presentation, typography::TextRole::axis, typography::Composition::visualization));
                g.setColour (COL_SPECTRUM_POST.withAlpha (0.78f));
                const auto row = plot.reduced (5.0f, 3.0f).toNearestInt();
                const auto line = juce::roundToInt (std::ceil (g.getCurrentFont().getHeight())) + 2;
                const auto font = g.getCurrentFont();
                const auto endLabel = [&] (const juce::String& text, juce::Rectangle<int> at) {
                    const auto width = juce::roundToInt (std::ceil (text_style::shownWidth (font, text))) + 4;
                    spectrum_corner_key::backing (g, at.withLeft (at.getRight() - width).toFloat(), state.presentation);
                    g.setColour (COL_SPECTRUM_POST.withAlpha (0.78f));
                    text_style::drawText (g, text, at, juce::Justification::centredRight, false); };
                endLabel ("0 dBFS", row.withHeight (line));
                endLabel (hypha::display_number::fixedAscii (-range, 0), row.withTop (row.getBottom() - line));
            }
            // SHAPE with no energy says so in the legend row already.
            if (! spectrum_painter::anyBand (told) && (! state.shapeObservation || spectrum_painter::anyBand (state.deltaValid)))
                spectrum_painter::paintTooQuiet (g, plot, state.presentation);
        }
        // 比較を出せない時（理由の字が出ている時）は、線の名も出さない。
        if (! state.midSideObservation
            && (state.absoluteObservation || state.comparisonStatus.isEmpty()))
            spectrum_corner_key::paint (g, plot, ! state.absoluteObservation,
                                        state.settings[display_settings::peak] != 1, state.presentation, false,
                                        // 300 の幅では右上の名に並ぶ。指している間はそれが消えるので、線の名の側に出す。
                                        state.haveMark && (! spectrum_geometry::viewOnly (scale) || probeNormalisedX >= 0.0f));
        if (state.lowScope && state.peaks != nullptr && ! state.midSideObservation && ! spectrum_geometry::viewOnly (scale))
            KIRIN_FREQ_CALL(peak_tags, paintPeakTags (g, plot, scale, *state.peaks, post, minimumHz, maximumHz, state.presentation, range));
    }
    if (! state.midSideObservation)
        KIRIN_FREQ_CALL(instrument_notes, spectrum_terrain::paintInstrumentNotes (g, plot, state.snapshot, ! state.absoluteObservation,
                                                state.presentation, state.shapeObservation, false, noteRow));
    if (focusLocked
        && state.focusTrail != nullptr && ! state.focusTrail->empty())
    {
        KIRIN_FREQ_CALL(focus_trail, spectrum_focus_painter::paint (
            g, spectrum_geometry::focusTrailBoundsFor (bounds), scale,
            *state.focusTrail, focusNormalisedX, scale <= 1.1f,
            state.shapeObservation, state.presentation));
    }
    if (probeNormalisedX >= 0.0f)
        KIRIN_FREQ_CALL(probe, paintProbe (g, outerPlot, plot, scale, probeNormalisedX,
                    minimumHz, maximumHz, state));
}
}
