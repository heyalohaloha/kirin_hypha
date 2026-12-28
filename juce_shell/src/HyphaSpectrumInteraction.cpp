#include "HyphaSpectrumWeakBands.h"
#include "HyphaSpectrumComponent.h"
#include "HyphaAnalysisUiText.h"

#include "HyphaSpectrumGeometry.h"
#include "HyphaSpectrumScope.h"
#include "HyphaSpectrumUiContract.h"
#include "HyphaKeyLight.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTextStyle.h"
#include "HyphaLanguage.h"

#include <algorithm>

namespace hypha
{
SpectrumComponent::AverageButton::AverageButton (SpectrumComponent& component)
    : Button ("AVG LIVE"), owner (component)
{
    setComponentID ("spectrum-average");
    setTooltip ("Choose frequency display averaging");
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (false);
}

bool SpectrumComponent::AverageButton::keyPressed (const juce::KeyPress& key)
{
    if (key.isKeyCode (juce::KeyPress::spaceKey))
        return Button::keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
    return Button::keyPressed (key);
}

void SpectrumComponent::AverageButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    const key_light::Scope light (*this);
    const auto scale = spectrum_geometry::visualScaleFor (owner.getLocalBounds().toFloat());
    const auto bounds = getLocalBounds().toFloat();
    surface_material::paintControl (g, bounds, over, down, true, COL_SPECTRUM_DELTA_BR, 3.0f * scale);
    g.setFont (monoFont (owner.presentationContext, typography::TextRole::navigation,
                         typography::Composition::visualization));
    g.setColour (COL_TEXT_SECONDARY);
    text_style::drawText (g, getButtonText(), bounds.toNearestInt(), juce::Justification::centred);
    if (hasKeyboardFocus (false))
    {
        g.setColour (COL_SPECTRUM_DELTA_BR);
        g.drawRoundedRectangle (bounds.reduced (1.0f), 3.0f * scale, 1.0f);
    }
}

void SpectrumComponent::resized()
{
    const auto bounds = getLocalBounds().toFloat();
    const auto scale = spectrum_geometry::visualScaleFor (bounds);
    const auto control = psbObservation ? juce::Rectangle<float>()
        : spectrum_geometry::averageBoundsFor (spectrum_geometry::plotBoundsFor (bounds), scale, absoluteObservation);
    averageButton.setBounds (control.toNearestInt());
    averageButton.setVisible (! control.isEmpty());
    const bool keyboardControls = ! spectrum_geometry::subviewBoundsFor (
        spectrum_geometry::plotBoundsFor (bounds), scale).isEmpty();
    setWantsKeyboardFocus (keyboardControls);
    setTitle (i18n::tr ("Frequency display"));
    setDescription (keyboardControls ? i18n::tr ("Escape clears a focused frequency.")
                                     : i18n::tr ("Frequency display"));
    requestInteractionRepaint();
}

void SpectrumComponent::showAverageMenu()
{
    if (! averageButton.isVisible()) return;
    auto menu = averageMenu();
    menu.setLookAndFeel (&getLookAndFeel());
    const juce::Component::SafePointer<SpectrumComponent> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&averageButton),
        [safe] (int item) { if (safe != nullptr) safe->chooseAverage (item); });
}

void SpectrumComponent::toggleSubview()
{
    psbObservation = ! psbObservation;
    resized();
    clearSnapshot();
    absolutePsbAvailable = deltaPsbAvailable = false;
    psbStatus = KIRIN_SPECTRUM_WARMING_UP;
    if (onSubviewChange) onSubviewChange();
    psbHoverBand = -1;
    hoverNormalisedX = -1.0f;
    setTooltip (psbObservation ? analysis_ui::psbOverviewTooltip (absoluteObservation)
                               : "Spectrum: frequency level and difference");
    requestInteractionRepaint();
}

void SpectrumComponent::toggleLowScope()
{
    if (onScopeChange && onScopeChange (! lowScope))
        setLowScope (! lowScope);
}

bool SpectrumComponent::keyPressed (const juce::KeyPress& key)
{
    // These are local to the focused page, never global transport shortcuts.
    if (key.getModifiers().isAnyModifierKeyDown()) return false;
    if (key.isKeyCode (juce::KeyPress::escapeKey) && focusFrequencyHz > 0.0f)
    {
        focusFrequencyHz = -1.0f; hoverNormalisedX = -1.0f;
        requestInteractionRepaint(); return true;
    }
    // Letters stay with the DAW and the Hypha key table: Spectrum / PSB and LOW are buttons only.
    return false;
}

void SpectrumComponent::paintOverChildren (juce::Graphics& g)
{
    if (! hasKeyboardFocus (false)) return;
    g.setColour (COL_SPECTRUM_DELTA_BR);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 3.0f, 1.0f);
}

void SpectrumComponent::mouseDown (const juce::MouseEvent& event)
{
    const auto bounds = getLocalBounds().toFloat();
    const float scale = spectrum_geometry::visualScaleFor (bounds);
    const auto outerPlot = spectrum_geometry::plotBoundsFor (bounds);
    if (spectrum_geometry::subviewBoundsFor (outerPlot, scale).contains (event.position))
    {
        toggleSubview();
        return;
    }
    if (psbObservation) return;
    const auto averageBounds = spectrum_geometry::averageBoundsFor (outerPlot, scale, absoluteObservation);
    if (averageBounds.contains (event.position))
    {
        showAverageMenu();
        return;
    }
    if (spectrum_geometry::lowBoundsFor (outerPlot, scale).contains (event.position))
    {
        toggleLowScope();
        return;
    }
    const auto plot = spectrum_geometry::dataPlotBoundsFor (
        bounds, ! absoluteObservation && focusFrequencyHz > 0.0f, displaySettings.rangeDb(), absoluteObservation);
    for (size_t index = 0; index < ui_contract::spectrumDisplayModeWidths.size(); ++index)
    {
        if (! spectrum_geometry::displayModeBoundsFor (
                index, outerPlot, scale).contains (event.position))
            continue;
        const auto requestedMode = static_cast<uint8_t> (index);
        if (requestedMode == channelMode)
            return;
        const bool stereoOnly = requestedMode == KIRIN_SPECTRUM_CHANNEL_SIDE
                             || requestedMode == KIRIN_SPECTRUM_SELECTION_MID_SIDE;
        const bool unavailable = (stereoOnly && controlInputChannels() != 2u)
                              || (requestedMode == KIRIN_SPECTRUM_SELECTION_MID_SIDE
                                  && ! absoluteObservation);
        const bool accepted = ! unavailable && onChannelModeChange
                           && onChannelModeChange (requestedMode);
        if (! accepted)
        {
            // Says what is missing: M/S needs the POST target, M/S and SIDE need a stereo input.
            const bool midSide = requestedMode == KIRIN_SPECTRUM_SELECTION_MID_SIDE;
            modeActionNotice = ! unavailable ? "MODE not changed. Choose again"
                : controlInputChannels() != 2u ? (midSide ? "M/S: stereo only" : "SIDE: stereo only")
                : "M/S: select POST";
            modeActionNoticeUntilMs = juce::Time::getMillisecondCounterHiRes() + 1'500.0;
            requestInteractionRepaint();
            return;
        }
        setDisplaySelection (requestedMode);
        requestInteractionRepaint();
        return;
    }

    const bool expanded = scale > 1.1f;
    if (focusFrequencyHz > 0.0f)
    {
        auto readout = midSideObservation
            ? spectrum_geometry::midSideReadoutBoundsFor (outerPlot, scale, expanded, absoluteObservation)
            : spectrum_geometry::readoutBoundsFor (outerPlot, scale, expanded, true, absoluteObservation);
        if (spectrum_geometry::focusClearBoundsFor (
                readout, scale).contains (event.position))
        {
            focusFrequencyHz = -1.0f;
            hoverNormalisedX = -1.0f;
            requestInteractionRepaint();
            return;
        }
    }
    if (! absoluteObservation && ! midSideObservation)
    {
        const auto selector = spectrum_geometry::deltaModeBoundsFor (outerPlot, scale);
        if (selector.contains (event.position))
        {
            const bool requestedShape = event.position.x >= selector.getCentreX();
            if (requestedShape != shapeObservation)
            {
                const auto latest = havePendingSnapshot ? pendingSnapshot : snapshot;
                const bool restore = havePendingSnapshot || haveSnapshot;
                shapeObservation = requestedShape;
                clearInteractionState();
                haveSnapshot = false;
                havePendingSnapshot = false;
                if (restore) setSnapshot (latest);
                else requestInteractionRepaint();
            }
            return;
        }
    }

    const auto markBounds = spectrum_geometry::markBoundsFor (outerPlot, scale);
    if (! absoluteObservation
        && focusFrequencyHz <= 0.0f && hoverNormalisedX < 0.0f
        && markBounds.contains (event.position))
    {
        if (haveMark && spectrum_geometry::markClearBoundsFor (
                markBounds, scale).contains (event.position))
        {
            markedDelta.fill (0.0f);
            markedDeltaValid.fill (0u);
            haveMark = false;
        }
        else if (haveSnapshot && currentSnapshotValid()
                 && spectrum_painter::anyBand (pendingTold())) // an all-quiet curve would be an empty mark
        {
            markedDelta = pendingDelta;
            markedDeltaValid = pendingDeltaValid;
            markedToldValid = pendingTold();
            markedEnd = (havePendingSnapshot ? pendingSnapshot : snapshot).presentation_end_samples;
            markedContinuity = spectrumContinuity;
            haveMark = true;
        }
        else
        {
            modeActionNotice = "Play, then MARK";
            modeActionNoticeUntilMs = juce::Time::getMillisecondCounterHiRes() + 1'500.0;
        }
        requestInteractionRepaint();
        return;
    }

    if (! currentSnapshotValid())
        return;
    const float controlsBottom = outerPlot.getY() + (spectrum_geometry::viewOnly (scale) ? 0.0f
        : (float) (ui_contract::spectrumChannelModeTop + ui_contract::spectrumChannelModeHeight) * scale);
    if (! plot.contains (event.position) || event.position.y < controlsBottom)
        return;
    const float normalised = spectrum_geometry::clampToBandCentreRange (
        juce::jlimit (0.0f, 1.0f,
            (event.position.x - plot.getX()) / plot.getWidth()));
    focusFrequencyHz = spectrum_geometry::frequencyForProbeNormalisedX (
        normalised, snapshot.min_hz, snapshot.max_hz);
    hoverNormalisedX = normalised;
    requestInteractionRepaint();
}
bool SpectrumComponent::captureWatchLowPeaks (KirinWatchSpectrumLowPeaksV1& out) const noexcept
{
    if (! isShowing() || ! lowScope || psbObservation || midSideObservation || ! signalActive || resumeCurve
        || ! currentSnapshotValid() || ! currentPostSnapshotValid() || ! peakReadout.ready()
        || spectrumContinuity == 0 || peakReadout.endSample < watchSegmentStart
        || spectrum_geometry::viewOnly (spectrum_geometry::visualScaleFor (getLocalBounds().toFloat()))
        || snapshot.min_hz != spectrum_scope::lowMinimumHz || snapshot.max_hz != spectrum_scope::lowMaximumHz)
        return false;
    out.sample_rate = snapshot.sample_rate;
    out.end_sample = peakReadout.endSample;
    out.continuity = spectrumContinuity;
    out.count = static_cast<uint32_t> (peakReadout.peaks.count);
    for (size_t i = 0; i < peakReadout.peaks.count; ++i)
    {
        out.hz[i] = peakReadout.peaks.found[i].hz;
        out.db[i] = peakReadout.peaks.found[i].level;
    }
    return true;
}

bool SpectrumComponent::captureWatchMarks (KirinWatchSpectrumMarksV1& out) const noexcept
{
    if (! isShowing() || absoluteObservation || psbObservation || midSideObservation
        || ! currentSnapshotValid() || ! signalActive || resumeCurve || ! haveSnapshot || spectrumContinuity == 0
        || !(snapshot.max_hz > snapshot.min_hz)) return false;
    out.sample_rate = snapshot.sample_rate;
    out.min_hz = snapshot.min_hz;
    out.max_hz = snapshot.max_hz;
    out.shape = shapeObservation ? 1 : 0;
    out.focus_hz = focusFrequencyHz > 0.0f ? focusFrequencyHz : hoverNormalisedX >= 0.0f
        ? spectrum_geometry::frequencyForProbeNormalisedX (
            hoverNormalisedX, snapshot.min_hz, snapshot.max_hz) : -1.0f;
    if (focusTrail && focusTrail->currentSampleRate() == snapshot.sample_rate && focusFrequencyHz > 0.0f)
    {
        const auto x = spectrum_geometry::clampToBandCentreRange (
            spectrum_geometry::normalisedXForFrequency (focusFrequencyHz, snapshot.min_hz, snapshot.max_hz));
        size_t first = 0;
        while (first < focusTrail->size() && focusTrail->endpointAt (first) < watchSegmentStart)
            ++first;
        const auto available = focusTrail->size() - first;
        const auto count = std::min (available, static_cast<size_t> (KIRIN_WATCH_FOCUS_TRAIL_CAPACITY));
        for (size_t i = 0; i < count; ++i)
        {
            const auto at = first + (count > 1 ? i * (available - 1) / (count - 1) : available - 1);
            out.trail_end[i] = focusTrail->endpointAt (at);
            out.trail_db[i] = focusTrail->valueAt (at, x);
        }
        out.trail_count = static_cast<uint32_t> (count);
    }
    if (haveMark && markedContinuity == spectrumContinuity && markedEnd >= watchSegmentStart)
    {
        out.have_mark = 1;
        out.mark_end = markedEnd;
        std::copy (markedDelta.begin(), markedDelta.end(), out.mark_db);
        std::copy (markedDeltaValid.begin(), markedDeltaValid.end(), out.mark_valid);
    }
    return true;
}

}
