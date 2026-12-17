#pragma once

#include <juce_graphics/juce_graphics.h>

#include "HyphaSpectrumPainter.h"
#include "HyphaAbsoluteSpectrumHistory.h"
#include "HyphaGuideFrequencyOverlay.h"
#include "HyphaSpectrumFocusTrail.h"
#include "HyphaPresentationContext.h"
#include "HyphaPairingLoopText.h"
#include "HyphaSpectrumAverage.h"
#include "HyphaSpectrumDisplay.h"
#include "kirin_hypha_ffi.h"

namespace hypha::spectrum_chrome
{
    juce::String frequencyReadoutText (float hz, float approximateBelowHz);
    // The same, with the note below 1 kHz where the position is exact enough to name one.
    juce::String frequencyAndNoteText (float hz, float approximateBelowHz);

    struct PaintState
    {
        const KirinSpectrumView& snapshot;
        const spectrum_painter::SpectrumBins& pre;
        const spectrum_painter::SpectrumBins& post;
        const spectrum_painter::SpectrumBins& delta;
        const spectrum_painter::SpectrumValidity& deltaValid;
        const spectrum_painter::SpectrumBins& readoutPre;
        const spectrum_painter::SpectrumBins& readoutPost;
        const spectrum_painter::SpectrumBins& readoutDelta;
        const spectrum_painter::SpectrumValidity& readoutDeltaValid;
        const spectrum_painter::SpectrumBins& mark;
        const spectrum_painter::SpectrumValidity& markValid;
        const spectrum_focus::FocusTrailHistory* focusTrail;
        const juce::String& actionNotice;
        const juce::String& comparisonStatus;
        const juce::String& analysisOwnerNames;
        const guide_frequency::Overlay& guideOverlay;
        const absolute_spectrum::History* absoluteHistory;
        const spectrum_painter::SpectrumBins& absolutePeakHold;
        bool absoluteObservation;
        bool midSideObservation;
        bool shapeObservation;
        bool haveSnapshot;
        bool snapshotValid;
        bool haveMark;
        float hoverNormalisedX;
        float focusFrequencyHz;
        uint8_t channelMode;
        uint8_t inputChannels;
        bool signalActive = true;
        presentation::Context presentation = presentation::defaultContext();
        live_compare::LoopPairingBlock pairingLoopBlock = live_compare::LoopPairingBlock::none;
        bool postSnapshotValid = false;
        bool lowScope = false;
        spectrum_average::Choice average = spectrum_average::Choice::live;
        display_settings::Values settings;
        const spectrum_peaks::Peaks* peaks = nullptr;
        spectrum_display::Backdrop* backdrop = nullptr;
        spectrum_painter::PathWorkspace* paths = nullptr;
        bool waitingForResume = false;
    };

    void paint (juce::Graphics& graphics,
                juce::Rectangle<float> bounds,
                const PaintState& state);
}
