#pragma once

#include <juce_graphics/juce_graphics.h>

#include "HyphaPerceptualHistory.h"
#include "HyphaPresentationContext.h"
#include "HyphaPairingLoopText.h"
#include "kirin_hypha_ffi.h"

namespace hypha::perceptual_painter
{
    struct PaintState
    {
        const KirinPerceptualView& snapshot;
        const perceptual_history::History& history;
        const juce::String& actionNotice;
        const juce::String& analysisOwnerNames;
        bool haveSnapshot;
        bool snapshotValid;
        uint8_t channelMode;
        uint8_t inputChannels;
        bool signalActive = true;
        presentation::Context presentation = presentation::defaultContext();
        live_compare::LoopPairingBlock pairingLoopBlock = live_compare::LoopPairingBlock::none;
        bool waitingForFresh = false;
    };

    void paint (juce::Graphics& graphics,
                juce::Rectangle<float> bounds,
                const PaintState& state);
}
