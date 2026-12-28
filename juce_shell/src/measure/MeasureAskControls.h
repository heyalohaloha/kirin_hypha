// Included only by MeasurePlanControlsLayout.h. While the quiet sounds play or the question
// stands, the panel holds only that: the other choices step aside, and the two answers
// (accept, Stop) stand large under the question.
    void layoutAskControls (juce::Rectangle<int> body)
    {
        if (role != Role::post || measureDisclosureBlocked || measureAbSelected()) return;
        const bool automatic = autoPresented();
        if (! automatic && ! measureResponsePresented()) return;
        const auto face = measure_face::twoPressFace (measurement, automatic);
        const bool stopHeld = signalStopHeld.action != 0 || signalStop.isMouseButtonDown();
        if (! automatic && face != measure_face::TwoPressFace::ask && ! stopHeld
            && signalStop.getBottom() > measure_face::askPanel (body).getY())
        {
            auto row = body.reduced (8).removeFromTop (26); // back to its place in the action row
            const auto width = measure_face::signalActionWidth (row.getWidth()) / 2;
            row.removeFromLeft (width);
            signalStop.setBounds (row.removeFromLeft (width).reduced (1, 0));
        }
        if (face == measure_face::TwoPressFace::none) return;
        for (auto* b : { &autoResume, &autoQuick, &autoFull, &resultMode, &nextResultPage, &lockPlan, &changePlan, &changeWave,
                         &changeFrequency, &changeLevel, &measureFileButton, &viewResultsButton })
            b->setVisible (false);
        for (auto& family : familyButtons)
            if (family) family->setVisible (false);
        resultSurface.setVisible (false);
        if (! automatic) repeatPlan.setVisible (false);
        if (face != measure_face::TwoPressFace::ask) return;
        auto& accept = automatic ? runAuto : repeatPlan;
        auto& halt = automatic ? stopAuto : signalStop;
        auto row = measure_face::askBoxes (measure_face::askPanel (body)).buttons;
        const bool large = row.getHeight() >= 50;
        const auto wanted = [this] (const juce::Button& b, int minimum) {
            return juce::jmax (minimum, measure_face::signalButtonWidth (presentationContext(), b.getButtonText(), 44) + 24); };
        const int gap = large ? 16 : 8;
        const int stopWidth = wanted (halt, large ? 140 : 72);
        const int acceptWidth = juce::jlimit (0, juce::jmax (0, row.getWidth() - stopWidth - gap),
                                              wanted (accept, large ? 300 : 160));
        row = row.withSizeKeepingCentre (acceptWidth + gap + stopWidth, row.getHeight());
        accept.setBounds (row.removeFromLeft (acceptWidth));
        accept.setPrimary (true);
        accept.setVisible (true);
        row.removeFromLeft (gap);
        // A Stop that is being held stays where the finger is.
        const auto& held = automatic ? autoStopHeld : signalStopHeld;
        if (held.action == 0 && ! halt.isMouseButtonDown()) halt.setBounds (row);
        halt.setVisible (true);
    }
