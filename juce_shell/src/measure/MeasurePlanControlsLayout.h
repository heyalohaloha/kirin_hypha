#pragma once

// Included only by MeasureActions.h.
    juce::String measureBlockCode() const
    {
        if (controlBlock == "BLOCKED POST" || controlBlock == "BLOCKED MODE") return controlBlock;
        const auto& status = autoPresented() ? measurement.automatic.status : measurement.signal.status;
        if (status.startsWith ("BLOCKED ")) return status;
        if (signalGeneration == 0 || ! onSignalRequest) return pathBlock;
        if (! onMeasureRequest) return "BLOCKED CONTROL";
        if (measureBusy()) return "BLOCKED PENDING";
        return controlBlock;
    }
    void refreshPlanControls()
    {
        const auto& status = autoPresented() ? measurement.automatic.status : measurement.signal.status;
        const auto& saved = measurement.automatic;
        // A fresh initial offer must not replace the last committed results.
        // A later step can only follow a start, which clears these states.
        const bool previousResult = saved.stage == measure_face::SessionStage::complete
            || (saved.stage == measure_face::SessionStage::stopped && saved.status.startsWith ("PARTIAL "));
        const bool eligible = signalReady && (! readProductSnapshots || previousResult || status.startsWith ("PRESS "))
            && signalGeneration != 0 && bool (onMeasureRequest) && bool (onSignalRequest)
            && ! measureBusy() && ! measureDisclosureBlocked;
        observeOffer (eligible);
        const bool ready = eligible && offerMature (autoPresented());
        const bool stopReady = signalGeneration != 0 && bool (onSignalRequest);
        const auto why = i18n::tr (measure_face::MeasureLayout::blockText (measureBlockCode()));
        unavailable::set (runAuto, ready, why);
        unavailable::set (stopAuto, stopReady, why);
        const bool confirm = eligible && (status.startsWith ("PRESS ") || (readProductSnapshots && previousResult));
        const bool japanese = i18n::current() == i18n::Language::japanese;
        const auto guidance = japanese
            ? juce::String::fromUTF8 ("master のメーターに音が出ていない事を見てから押してください")
            : juce::String ("Check that the master meter is silent before pressing.");
        juce::String prompt;
        if (confirm)
        {
            if (previousResult)
                prompt = japanese ? juce::String::fromUTF8 ("確認 −60 dBFS") : juce::String ("Check -60 dBFS");
            else if (status == "PRESS BODY")
                prompt = japanese ? juce::String::fromUTF8 ("測定を始める") : juce::String ("Start measurement");
            else
                prompt = (japanese ? juce::String::fromUTF8 ("確認 ") : juce::String ("Check "))
                       + status.fromFirstOccurrenceOf (juce::String::fromUTF8 (" · "), false, false);
        }
        runAuto.setButtonText (confirm && autoPresented() ? prompt : juce::String ("AUTO MEASURE"));
        repeatPlan.setButtonText (confirm && ! autoPresented() ? prompt : juce::String ("REMEASURE"));
        const auto reason = confirm ? guidance : ! stopReady ? why
            : measureBusy() ? measure_face::plot::stageLabel (measurement.automatic.stage)
            : ready ? juce::String() : why;
        if (measurement.disabledReason != reason)
        {
            measurement.disabledReason = reason;
            repaint (bodyArea);
        }
        unavailable::set (repeatPlan, ready && hasSelectedPlan() && ! selectedSignal().passive(), hasSelectedPlan() ? why : juce::String ("Select the measurement plan again"));
        if (confirm)
        {
            auto& button = autoPresented() ? runAuto : repeatPlan;
            button.setTooltip (guidance);
            if (lastGuidance != signalGeneration && onActionNotice && offerVisible (autoPresented()))
            {
                lastGuidance = signalGeneration;
                onActionNotice (guidance);
            }
        }
    }
    void layoutPlanControls (juce::Rectangle<int> body, bool available)
    {
        if (role != Role::post) return;
        const bool autoVisible = available && autoPresented();
        const bool signalVisible = available && measureResponsePresented() && hasSelectedPlan()
            && measurement.signal.viewingPlan && ! measureDisclosureBlocked && ! measureAbSelected();
        const auto content = measure_face::MeasureLayout::content (body);
        const measure_face::MeasureLayout layout (content);
        const int pages = resultPages (body);
        measurement.page = juce::jlimit (0, pages - 1, measurement.page);
        resultSurface.setBounds (content);
        resultSurface.setVisible (autoVisible);
        for (auto* b : { &runAuto, &stopAuto, &resultMode, &nextResultPage, &lockPlan, &repeatPlan, &changePlan,
                         &changeWave, &changeFrequency, &changeLevel })
        {
            b->setPresentationContext (presentationContext());
            b->setVisible (false);
        }
        auto row = body.reduced (8).removeFromTop (26);
        row.removeFromRight (measure_face::modeControlWidth (row.getWidth()));
        const auto show = [] (juce::Button& b, juce::Rectangle<int> box) {
            if (box.getWidth() <= 0) return;
            b.setBounds (box.reduced (2, 1));
            b.setVisible (true);
        };
        if (autoVisible)
        {
            const auto strip = measure_face::AutoActionStrip (row, false);
            show (runAuto, strip.run);
            show (stopAuto, strip.stop);
            if (pages > 1)
            {
                nextResultPage.setButtonText (juce::String (measurement.page + 1) + " / " + juce::String (pages) + "  >");
                const bool compact = compactAutoSave (body);
                auto pager = measure_face::autoPagerStrip (layout, compact);
                if (compact) pager = pager.removeFromRight (54);
                show (nextResultPage, pager);
            }
        }
        if (autoVisible) layoutMeasureFile (body, true);
        if (available && measureResponsePresented() && ! measureDisclosureBlocked && ! measureAbSelected() && ! selectedSignal().passive() && hasResultSeries())
        {
            resultMode.setButtonText (signalVisible ? "RESULT" : "PLAN");
            show (resultMode, layout.controls.withLeft (layout.controls.getRight() - 106));
            const auto& sig = measurement.signal;
            if (! sig.viewingPlan && sig.hasPages())
            {
                nextResultPage.setButtonText (juce::String (int (sig.response.page) + 1) + " / " + juce::String (int (sig.responsePages())) + "  >");
                show (nextResultPage, layout.controls.withTrimmedRight (106).withLeft (layout.controls.getRight() - 210));
            }
        }
        for (int i = 0; i < 8; ++i)
        {
            auto& button = familyButtons[std::size_t (i)];
            if (! button) continue;
            button->setVisible (false);
            if (! signalVisible || selectedSignal().passive()) continue;
            const auto name = measure_face::MeasureLayout::familyAt (i);
            const auto& plans = measurement.signal.plans;
            const bool offered = std::any_of (plans.begin(), plans.end(),
                [name] (const auto& item) { return item.usable() && ! item.passive() && item.family == name; });
            const auto display = measure_face::MeasureLayout::displayFamily (name);
            if (button->getButtonText() != display) button->setButtonText (display);
            button->setTitle (display);
            button->context = presentationContext();
            button->setToggleState (selectedSignal().family == name, juce::dontSendNotification);
            unavailable::set (*button, offered && ! selectedSignal().locked,
                              selectedSignal().locked ? "Unlock the plan to edit" : "No other plan");
            show (*button, layout.familyRow (i));
        }
        if (! signalVisible || selectedSignal().passive()) return;
        const auto& s = selectedSignal();
        const auto& step = s.segments[s.focus];
        auto bottom = layout.controls;
        if (resultMode.isVisible()) bottom.removeFromRight (106);
        show (repeatPlan, bottom.removeFromRight (128));
        show (lockPlan, bottom.removeFromRight (74));
        lockPlan.setToggleState (s.locked, juce::dontSendNotification);
        if (bottom.getWidth() < 300) return;
        changeFrequency.setButtonText (juce::String (step.hz, 1) + " Hz");
        changeLevel.setButtonText (juce::String (step.peakDbfs, 1) + " dBFS");
        for (auto* b : { &changePlan, &changeWave, &changeFrequency, &changeLevel })
            unavailable::set (*b, ! s.locked, "Unlock the plan to edit");
        unavailable::set (changePlan, ! s.locked && ! measurement.signal.plans.empty(),
                          s.locked ? "Unlock the plan to edit" : "No other plan");
        const int width = bottom.getWidth() / 4;
        for (auto* b : { &changePlan, &changeWave, &changeFrequency, &changeLevel })
            show (*b, bottom.removeFromLeft (width));
    }
