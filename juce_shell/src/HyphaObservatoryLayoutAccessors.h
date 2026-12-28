    // The AUTO content area under the action row (tests and layout share the product's geometry).
    juce::Rectangle<int> autoContentBounds() const { return measureContent (bodyArea); }
    juce::Rectangle<int> timeHistoryBounds() const noexcept { return timeHistoryArea; }
    juce::Rectangle<int> analysisBodyBounds() const noexcept;
    juce::Rectangle<int> timeNavigationBounds() const noexcept;
    juce::Rectangle<int> connectionBounds() const noexcept { return connectionArea; }
    juce::Rectangle<int> guideBounds() const noexcept { return guideArea; }
    juce::Rectangle<int> liveNowBounds() const noexcept { return liveNowArea; } // "Now hearing: PRE/POST"
    juce::Rectangle<int> sessionBounds() const noexcept { return sessionArea; }
    int footerMenuSizeStart() const noexcept
    {
        auto edge = footerArea.getRight();
        for (const auto* button : { &operationsButton, &sizeButton })
            if (button->isVisible() && footerArea.contains (button->getBounds().getCentre()))
                edge = juce::jmin (edge, button->getX() - 4);
        return edge;
    }
    bool footerSaysNothingNew() const noexcept { return feedbackText.isEmpty() && chainReadoutText.isEmpty(); }
    // The first press went through: its question or its measurement is on the panel.
    bool measureUnderWay() const
    { return measurement.active() || measure_face::twoPressFace (measurement, autoPresented()) != measure_face::TwoPressFace::none; }
    bool measureConfirmed() const noexcept { return measurement.automatic.stage == measure_face::SessionStage::measuring; }
    juce::Rectangle<int> footerBounds() const noexcept { return footerArea; } // the footer row's panel
    // The part of a full-width notice row right of `x`, over the footer's controls. Empty in a one-row footer.
    juce::Rectangle<int> footerNoticeBeside (int x) const noexcept
    {
        if (statusStripOverBody || feedbackText.isEmpty() || statusStrip.getRight() <= x
            || statusStrip.getHeight() >= footerArea.getHeight()) return {};
        return statusStrip.withLeft (juce::jmax (x, statusStrip.getX())).getIntersection (footerArea);
    }
    // Where feedback and a running capture are shown: the footer's session line, or, where the
    // footer folds into the header, a strip over the bottom edge of the body (statusStripFolded).
    juce::Rectangle<int> statusStripBounds() const noexcept { return statusStrip; }
    juce::Rectangle<int> footerFrame() const noexcept { return footerArea; }
    // Whose bottom a fault card stands on: above the footer, or inside the VU face, which has none.
    juce::Rectangle<int> cardRoom() const noexcept
    { return hybridVuVisible() ? getLocalBounds().reduced (6) : footerArea.translated (0, -footerArea.getHeight() - 2); }
    // The body ends above the fault card, so the card covers no line, axis or number.
    void setCardReserve (int height) { if (height != cardReserve) { cardReserve = height; resized(); repaint(); } }
    int cardReserve = 0;
    bool statusStripFolded() const noexcept { return statusStripOverBody; }
