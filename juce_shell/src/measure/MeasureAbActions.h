// Included inside HyphaObservatoryView (public): the response A/B pins, their
// presentation and their overflow menu. Message thread only.
    bool needsMeasureAbRefresh (std::uint64_t token) const noexcept
    {
        return ! measureAbPresented || measureAbToken != token;
    }
    void setMeasureAb (std::uint64_t token, const KirinMeasureAbView& data, std::uint8_t status)
    {
        if (! measureAbControlsReady)
        {
            measureAbControlsReady = true;
            for (auto* button : { &measureAbA, &measureAbB, &measureAbViewButton })
            {
                button->setMouseCursor (juce::MouseCursor::PointingHandCursor);
                addChildComponent (*button);
            }
            measureAbA.setComponentID ("measure-response-pin-a");
            measureAbB.setComponentID ("measure-response-pin-b");
            measureAbViewButton.setComponentID ("measure-response-ab");
            measureAbA.onClick = [this] { pinMeasureAb (KIRIN_MEASURE_AB_SLOT_A); };
            measureAbB.onClick = [this] { pinMeasureAb (KIRIN_MEASURE_AB_SLOT_B); };
            measureAbViewButton.setClickingTogglesState (true);
            measureAbViewButton.onClick = [this] {
                if (! measureResponsePresented() || measureDisclosureBlocked || ! measureAbPresented
                    || (measureAbSelected() && ! hasMeasureAbSelection()))
                {
                    measureAbViewButton.setToggleState (false, juce::dontSendNotification);
                    return changedMeasureChoice();
                }
                measureAbSelectionChanged();
            };
        }
        ++measureAbMenuRevision;
        measureAbPresented = true;
        measureAbToken = token;
        measureAbData = data;
        measureAbStatus = status;
        resized();
        repaint();
    }
    void clearMeasureAbPresentation()
    {
        if (! measureAbPresented) return;
        ++measureAbMenuRevision;
        measureAbPresented = false;
        measureAbNeedsOverflow = false;
        measureAbToken = 0;
        measureAbStatus = KIRIN_MEASURE_AB_UNAVAILABLE;
        measureAbData.a_count = measureAbData.b_count = measureAbData.current_count = 0;
        measureAbData.current_harmonics = measureAbData.a_harmonics = measureAbData.b_harmonics = {};
        measureAbViewButton.setToggleState (false, juce::dontSendNotification);
        for (auto* button : { &measureAbA, &measureAbB, &measureAbViewButton })
            button->setVisible (false);
    }
    struct MeasureAbMenuOffer
    {
        std::uint64_t revision = 0;
        bool pin = false, compare = false, selected = false;
    };

    MeasureAbMenuOffer measureAbMenuOffer() const noexcept
    {
        if (! measureResponsePresented() || ! measureAbPresented || measureDisclosureBlocked
            || ! measureAbNeedsOverflow)
            return {};
        return { measureAbMenuRevision,
                 canPinMeasureAb() && ! measureAbA.isVisible() && ! measureAbB.isVisible(),
                 hasMeasureAbSelection() && ! measureAbViewButton.isVisible(),
                 measureAbSelected() };
    }

    void selectMeasureAbFromMenu (MeasureAbMenuOffer offered, std::uint8_t slot)
    {
        const auto current = measureAbMenuOffer();
        if (offered.revision != current.revision || offered.selected != current.selected) return changedMeasureChoice();
        if (slot == 0 && offered.compare && current.compare)
        {
            measureAbViewButton.setToggleState (! current.selected, juce::dontSendNotification);
            measureAbSelectionChanged();
        }
        else if ((slot == KIRIN_MEASURE_AB_SLOT_A || slot == KIRIN_MEASURE_AB_SLOT_B)
                 && offered.pin && current.pin)
            pinMeasureAb (slot);
        else changedMeasureChoice();
    }

    std::function<void (std::uint64_t, std::uint8_t)> onMeasureAbPin;
