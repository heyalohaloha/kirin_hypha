    void layoutMeasureAb (juce::Rectangle<int> body, bool available)
    {
        if (! measureAbControlsReady) return;
        const auto purpose = i18n::tr ("Compare measured curves, not audio");
        measureAbViewButton.setTitle (purpose);
        measureAbViewButton.setTooltip (purpose);
        measureAbA.setTitle (i18n::tr ("Pin the measured curve as A"));
        measureAbB.setTitle (i18n::tr ("Pin the measured curve as B"));
        const bool visible = available && measureResponsePresented() && measureAbPresented;
        auto row = body.reduced (8).removeFromTop (26);
        const auto modes = measure_face::modeControlWidth (row.getWidth());
        row.removeFromLeft (measure_face::signalActionWidth (row.getWidth()));
        row.removeFromRight (modes);
        const bool compact = row.getWidth() < 116;
        const int compareWidth = compact ? 44 : 50;
        const int pinWidth = compact ? 27 : 32;
        const bool fits = row.getWidth() >= compareWidth + 2 * pinWidth;
        measureAbNeedsOverflow = visible && ! fits;
        row = row.removeFromRight (juce::jmin (122, row.getWidth()));
        measureAbViewButton.setBounds (row.removeFromRight (compareWidth).reduced (1, 0));
        measureAbB.setBounds (row.removeFromRight (pinWidth).reduced (1, 0));
        measureAbA.setBounds (row.removeFromRight (pinWidth).reduced (1, 0));
        const bool haveSelection = hasMeasureAbSelection();
        measureAbViewButton.setVisible (visible && fits && haveSelection);
        if (! haveSelection)
            measureAbViewButton.setToggleState (false, juce::dontSendNotification);
        const bool pin = visible && fits && canPinMeasureAb();
        measureAbA.setVisible (pin);
        measureAbB.setVisible (pin);
    }
