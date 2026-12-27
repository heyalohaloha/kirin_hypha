#pragma once

// Included only by MeasureActions.h.
    // Stop means the series of takes on screen when it was pressed. The press is
    // kept until it is sent: hiding or disabling the button never drops it, and a
    // later, different series never receives it (the editor checks the action id).
    struct HeldStop { std::uint64_t action {}; bool sent {}; };
    HeldStop autoStopHeld, signalStopHeld;
    std::uint64_t signalAction {};
    void noteStopPress (const juce::Button& button, HeldStop& held)
    {
        if (button.isDown()) { if (held.action == 0) held = { signalAction, false }; }
        else if (button.getState() == juce::Button::buttonNormal && button.isVisible() && button.isEnabled()
                 && button.isMouseButtonDown()) held = {}; // dragged off: the user cancelled
    }
    void sendStop (HeldStop& held)
    {
        const auto action = held.action != 0 ? held.action : signalAction;
        held = {};
        if (action != 0 && onSignalRequest) onSignalRequest (false, action, measureFileModeRevision);
        else if (onActionNotice && ! measureDisclosureBlocked)
            onActionNotice (i18n::tr ("That measurement has already ended."));
    }
    void settleStopPresses()
    {
        const auto settle = [this] (const juce::Button& button, HeldStop& held) {
            if (held.action == 0) return;
            if (held.sent) { if (! button.isMouseButtonDown()) held = {}; return; }
            if (button.isVisible() && button.isEnabled()) return;
            held.sent = true;
            if (onSignalRequest) onSignalRequest (false, held.action, measureFileModeRevision);
        };
        settle (stopAuto, autoStopHeld);
        settle (signalStop, signalStopHeld);
    }
    juce::String observedNextStartBlock (bool automatic) const
    {
        if (measure_face::preGuided (controlBlock) || controlBlock == "BLOCKED POST" || controlBlock == "BLOCKED MODE"
            || controlBlock == "BLOCKED AU LOGIC STOPPED CALLBACK"
            || measure_face::preferCurrentFormatNotice (controlBlock.toRawUTF8())
            || measure_face::preferObservedPlaybackNotice (controlBlock.toRawUTF8())
            || measure_face::MeasureLayout::preferObservedAaxBlock (controlBlock)) return controlBlock;
        const auto& status = automatic ? measurement.automatic.status : measurement.signal.status;
        if (status.startsWith ("BLOCKED ")) return status;
        // A complete/partial accepted AUTO result stays bound to its run.
        // The current SIGNAL snapshot here is availability for a different start.
        if (automatic && measurement.signal.status.startsWith ("BLOCKED ")) return measurement.signal.status;
        return controlBlock.startsWith ("BLOCKED ") ? controlBlock : juce::String {};
    }
    juce::String measureBlockCode() const
    {
        const auto block = observedNextStartBlock (autoPresented());
        if (block.isNotEmpty()) return block;
        if (signalGeneration == 0 || ! onSignalRequest) return pathBlock;
        if (! onMeasureRequest) return "BLOCKED CONTROL";
        if (measureBusy()) return "BLOCKED PENDING";
        return controlBlock;
    }
    juce::String measureCopyCode (const juce::String& code) const
    {
        return measure_face::substituteUnverifiedStoppedCopy (stoppedFamilyMissing,
                   ! signalReady && ! measureBusy() && ! measureDisclosureBlocked && (autoPresented() || measureResponsePresented()),
                   { code.toRawUTF8(), code.getNumBytesAsUTF8() }) ? juce::String (measure_face::unverifiedStoppedCopy) : code;
    }
    void refreshPlanControls()
    {
        const auto& status = autoPresented() ? measurement.automatic.status : measurement.signal.status;
        const auto& saved = measurement.automatic;
        // A fresh initial offer must not replace the last committed results.
        // A later step can only follow a start, which clears these states.
        const bool previousResult = saved.stage == measure_face::SessionStage::complete
            || (saved.stage == measure_face::SessionStage::stopped && saved.status.startsWith ("PARTIAL "));
        const auto nextBlock = observedNextStartBlock (autoPresented());
        // A hidden SIGNAL result must not block AUTO; native signalReady still decides.
        const bool freshHiddenAuto = autoPresented() && saved.hiddenForeignResult;
        const bool eligible = nextBlock.isEmpty() && signalReady && (! readProductSnapshots || previousResult || freshHiddenAuto || status.startsWith ("PRESS "))
            && signalGeneration != 0 && bool (onMeasureRequest) && bool (onSignalRequest)
            && ! measureBusy() && ! measureDisclosureBlocked;
        observeOffer (eligible);
        const bool ready = eligible && offerMature (autoPresented());
        const bool stopReady = signalGeneration != 0 && bool (onSignalRequest);
        const auto blockCode = measureBlockCode();
        const auto copyCode = measureCopyCode (blockCode);
        const bool visibleRemeasure = measureResponsePresented() && hasSelectedPlan()
                                    && ! selectedSignal().passive() && ! measureDisclosureBlocked;
        auto why = i18n::tr (measure_face::MeasureLayout::blockText (copyCode));
        if (measure_face::MeasureLayout::ordinaryRemeasurePendingCopy (copyCode, visibleRemeasure, ready, measureBusy()))
            why += "\n" + i18n::tr ("Remeasure is not available yet.");
        const bool stoppedSetupNotice = measure_face::showUnverifiedStoppedCopy (stoppedFamilyMissing,
            ! signalReady && ! measureBusy() && ! measureDisclosureBlocked && (autoPresented() || measureResponsePresented()),
            { blockCode.toRawUTF8(), blockCode.getNumBytesAsUTF8() });
        measurement.stoppedFamilyNotice = copyCode == measure_face::unverifiedStoppedCopy;
        if (stoppedSetupNotice && ! measurement.stoppedFamilyNotice)
            why += "\n" + i18n::tr ("Use SOUND for playback");
        const auto ordinarySoundHelp = i18n::tr ("SOUND compares the same 400 ms of playback. No test tone.")
            + "\n" + i18n::tr ("Play a passage through PRE and POST in the DAW.");
        const auto soundHelp = stoppedSetupNotice
            ? i18n::tr ("Use SOUND for playback") + "\n" + ordinarySoundHelp : ordinarySoundHelp;
        if (measureSound.getTooltip() != soundHelp)
        {
            measureSound.setDescription (soundHelp);
            measureSound.setTooltip (soundHelp);
        }
        const bool askBuffer = deviceBufferAsked();
        const auto bufferLabel = i18n::tr (measure_face::chooseDeviceBufferLabel);
        const auto bufferReason = i18n::tr (measure_face::chooseDeviceBufferReason (copyCode));
        const auto bufferHelp = measure_face::chooseDeviceBufferHelp (copyCode, [] (const char* text) { return i18n::tr (text); });
        const auto disabledStartReason = i18n::tr (eligible && ! ready
            ? juce::String (measure_face::confirmationNotReady)
            : measure_face::MeasureLayout::startBlockText (copyCode));
        if (askBuffer) unavailable::set (runAuto, true, {});
        else unavailable::set (runAuto, ready, disabledStartReason);
        unavailable::set (stopAuto, stopReady, why);
        // A cut list can continue, or Start over was chosen over it: the main button is gold while it can be pressed.
        if (saved.resumable && ! measurement.active())
            runAuto.setColour (juce::TextButton::textColourOffId, juce::Colour { 0xffedcf96 });
        else
            runAuto.removeColour (juce::TextButton::textColourOffId);
        // Stop stands out only while there is something to stop: a measurement,
        // a test signal that still holds POST muted, or the question before the second press.
        const juce::String held ("BLOCKED SIGNAL OUTPUT");
        const auto asked = [this] (bool automaticFace) {
            return measure_face::twoPressFace (measurement, automaticFace) == measure_face::TwoPressFace::ask; };
        if (measurement.active() || nextBlock == held || controlBlock == held || asked (true))
            stopAuto.setColour (juce::TextButton::textColourOffId, juce::Colour { 0xffedcf96 });
        else
            stopAuto.removeColour (juce::TextButton::textColourOffId);
        if (measurement.active() || nextBlock == held || controlBlock == held || asked (false))
            signalStop.setColour (juce::TextButton::textColourOffId, juce::Colour { 0xffedcf96 });
        else
            signalStop.removeColour (juce::TextButton::textColourOffId);
        stopAuto.setTooltip (stopReady && measurement.active() && saved.measured > 0
            ? i18n::tr ("Stop now. Items already measured are kept and can be saved.") : juce::String {});
        const bool confirm = !askBuffer && eligible
            && (status.startsWith ("PRESS ") || freshHiddenAuto || (readProductSnapshots && previousResult));
        const bool japanese = i18n::current() == i18n::Language::japanese;
        const bool asking = measure_face::asksAfterQuiet (measure_face::stepWords (status));
        const bool automatic = autoPresented();
        // The second press authorises the remainder, including the measurement.
        const auto prompt = ! confirm ? juce::String {}
            : i18n::tr (asking ? "Start measurement" : u8"Check −60 dBFS");
        const bool firstPress = confirm && ! asking && ! previousResult;
        // A stopped list that will continue: its first press says so; later levels read as always.
        const bool resume = saved.continuing && automatic && ! asking && (confirm || ! measurement.active());
        // Set first: every sentence below names the button by the words on it.
        runAuto.setButtonText (askBuffer ? bufferLabel : resume ? i18n::tr ("Resume") : confirm && automatic ? prompt : i18n::tr ("AUTO MEASURE"));
        const bool hasPlan = hasSelectedPlan();
        const bool actionablePlan = hasPlan && ! selectedSignal().passive();
        const auto planBlock = askBuffer ? bufferHelp : ! hasPlan ? i18n::tr ("Select the measurement plan again")
            : ! actionablePlan ? i18n::tr ("This SIGNAL plan only reads a saved result. Choose a measurement plan to start.")
                               : why;
        // SIGNAL reads the same sentences as AUTO.
        const auto guidance = ! automatic && ! actionablePlan ? planBlock
            : measure_face::MeasureLayout::confirmationHelp (ready, japanese, asking);
        const bool repeatLabelChanged = repeatPlan.getButtonText() != (askBuffer ? bufferLabel : confirm && ! autoPresented() ? prompt : i18n::tr ("REMEASURE"));
        repeatPlan.setButtonText (askBuffer ? bufferLabel : confirm && ! autoPresented() ? prompt : i18n::tr ("REMEASURE"));
        const auto disabledPlanReason = ! hasPlan ? i18n::tr ("SIGNAL plan not selected.\nSelect the measurement plan.")
            : ! actionablePlan ? i18n::tr (measure_face::MeasureLayout::startBlockText ("BLOCKED PLAN LISTEN ONLY"))
                              : disabledStartReason;
        runAuto.setTitle (askBuffer || ready ? runAuto.getButtonText() : disabledStartReason);
        repeatPlan.setTitle (askBuffer || (ready && actionablePlan) ? repeatPlan.getButtonText() : disabledPlanReason);
        auto nextReason = askBuffer ? bufferLabel : ! measure_face::preGuided (copyCode) && ! measureBusy() && (nextBlock.isNotEmpty() || stoppedSetupNotice) // PRE の案内は上の 1 か所だけ
            ? i18n::tr (measure_face::MeasureLayout::autoInventoryBlockText (copyCode)) : juce::String {};
        if (! askBuffer && stoppedSetupNotice && ! measurement.stoppedFamilyNotice && nextReason.isNotEmpty())
            nextReason += "\n" + i18n::tr ("Use SOUND for playback");
        // 終わった結果がある間の今の状態は「測定完了」の 1 つ。次の支度の待ちは重ねて出さない（釦の説明には残る）。
        const bool quietWait = automatic && saved.stage == measure_face::SessionStage::complete && ! askBuffer && ! ready
            && (copyCode.isEmpty() || copyCode == "BLOCKED ADMISSION" || copyCode.endsWith (" INITIALISING") || copyCode == "BLOCKED AU CLOCK PENDING");
        if (measurement.nextStartReason != nextReason)
        {
            measurement.nextStartReason = nextReason;
            repaint (bodyArea);
        }
        const auto accessibleReason = askBuffer ? bufferHelp : ! ready ? disabledStartReason : nextReason.isNotEmpty() ? why : juce::String {};
        runAuto.setDescription (accessibleReason);
        runAuto.setTooltip (accessibleReason);
        // The prior result keeps its own heading. The current confirmation still
        // carries its normal instructions on the control, not over that result.
        const bool showingPriorAutoResult = automatic && previousResult;
        // A list that stopped on its own says why above what to press, in place of
        // the ordinary first-press sentence. An unknown device buffer is asked first.
        const bool cut = automatic && saved.endedOnItsOwn() && ! measurement.active();
        const auto cutKind = measure_face::autoEndKind (
            static_cast<signal_product::wait_cause::Cause> (saved.endCause));
        const auto reason = askBuffer ? bufferReason : quietWait ? juce::String() : cut ? measure_face::autoEndReason (cutKind, japanese, saved.endChannels) + "\n"
                + measure_face::autoEndNextStep (cutKind, japanese, runAuto.getButtonText(), ready, measure_face::namesNoCause (copyCode) ? juce::String() : why, saved.resumeOnRelease, saved.resumable && saved.continuing)
                + (saved.checkRefused ? "\n" + measure_face::autoEndCheckRefused (japanese) : juce::String())
            : confirm ? (showingPriorAutoResult ? juce::String {} : guidance)
            : showingPriorAutoResult && nextReason.isNotEmpty() && ! measurement.stoppedFamilyNotice ? juce::String {} // 見出しの「次の測定：…」の 1 か所だけ
            : ! stopReady ? why
            : measureBusy() ? measure_face::plot::stageLabel (measurement.automatic.stage)
            : ready || (showingPriorAutoResult && copyCode == "BLOCKED ADMISSION") ? juce::String() : why; // 結果の上に準備の文を重ねない
        // The one-line form of the first-press guidance, for the smallest panel.
        const auto brief = askBuffer ? bufferLabel : cut ? measure_face::autoEndShortReason (cutKind, japanese, saved.endChannels)
            : firstPress && automatic
            ? i18n::tr (ready ? "Watch the master meter while you press." : "Wait for the Start button.") : juce::String {};
        // While Hypha itself is checking (nothing for the user to do yet) the sentence carries a turning mark.
        const bool checking = ! ready && ! askBuffer && ! quietWait && ! cut && ! measureBusy() && reason.isNotEmpty()
            && ((confirm && ! showingPriorAutoResult) || copyCode == "BLOCKED ADMISSION" || copyCode.endsWith (" INITIALISING")
                || copyCode == "BLOCKED AU CLOCK PENDING" || copyCode == "BLOCKED CUBASE READING PAIR");
        const int checkingPhase = checking ? hypha::checking_mark::phaseAt (juce::Time::getMillisecondCounterHiRes()) : -1;
        if (measurement.disabledReason != reason || measurement.shortReason != brief || measurement.checkingPhase != checkingPhase)
        {
            measurement.checkingPhase = checkingPhase;
            measurement.disabledReason = reason;
            measurement.shortReason = brief;
            // The cards start under this sentence: a line more or less moves the places that open them too.
            if (automatic && measureContent (bodyArea) != resultSurface.getBounds()) layoutPlanControls (bodyArea, true);
            repaint (bodyArea);
        }
        if (askBuffer) unavailable::set (repeatPlan, true, {});
        else unavailable::set (repeatPlan, ready && actionablePlan, disabledPlanReason);
        const auto planHelp = askBuffer ? bufferHelp : ! (ready && actionablePlan) ? disabledPlanReason
            : confirm && ! automatic ? guidance : juce::String();
        repeatPlan.setDescription (planHelp);
        repeatPlan.setTooltip (planHelp);
        if (confirm)
        {
            auto& button = autoPresented() ? runAuto : repeatPlan;
            const auto actionHelp = button.isEnabled() ? guidance : automatic ? disabledStartReason : disabledPlanReason;
            if (automatic)
                unavailable::set (button, ready, actionHelp);
            button.setDescription (actionHelp);
            button.setTooltip (actionHelp);
            if (! cut && ! showingPriorAutoResult && (! automatic || ready) && lastGuidance != signalGeneration && onActionNotice && offerVisible (automatic))
            {
                lastGuidance = signalGeneration;
                onActionNotice (actionHelp);
            }
        }
        // The panel already says why it stopped; the footer then gives only what to do next.
        if (askBuffer || ! cut) runAuto.getProperties().remove ("hyphaFooterHelp");
        else runAuto.getProperties().set ("hyphaFooterHelp", reason.fromFirstOccurrenceOf ("\n", false, false));
        if (! askBuffer && cut)
        {
            const auto controlReason = reason + (runAuto.getDescription().isNotEmpty() && runAuto.getDescription() != reason
                ? "\n" + runAuto.getDescription() : juce::String {});
            runAuto.setDescription (controlReason);
            runAuto.setTooltip (controlReason);
        }
        if (repeatLabelChanged) layoutSignalActions (bodyArea, ! measureDisclosureBlocked); // the slot follows its words
    }
#include "DeviceBufferActions.h"
#include "MeasureAskControls.h"
    std::function<void (std::uint8_t)> onAutoPlanChanged;
    // Planned minutes of QUICK and FULL, given by the editor: the view does not call
    // the engine. 0 (not given) shows the list's name without a time.
    void restoreAutoPlanMinutes (int quick, int full) { autoPlanListMinutes = { quick, full }; }
    std::function<void (bool)> onAutoContinuationChosen;
    void restoreAutoPlan (std::uint8_t plan)
    {
        if (role != Role::post || plan > 1u || autoPlanChoice == plan) return;
        autoPlanChoice = plan;
        measurement.autoQuickPlan = plan == 0; // visual preview only
        layoutPlanControls (bodyArea, autoPresented());
        repaint (bodyArea);
    }
    bool autoChoicePending() const
    {
        return measurement.active() || measure_face::asksAfterQuiet (measure_face::stepWords (measurement.automatic.status));
    }
    int autoPlanMenuChoice() const noexcept
    {
        return measure_face::auto_narrow::choiceInMenu (autoPresented(), autoChoicePending(), measurement.autoChoiceWidth,
                                                         measurement.automatic.resumable)
            ? static_cast<int> (autoPlanChoice) : -1;
    }
    bool autoResumeInMenu() const noexcept { return autoPlanMenuChoice() >= 0 && measurement.automatic.resumable; }
    bool autoResumeChosen() const noexcept { return measurement.automatic.continuing; }
    void selectAutoPlanFromMenu (std::uint8_t plan)
    {
        if (autoPlanMenuChoice() < 0 || plan > 1u) return changedMeasureChoice();
        if (measurement.automatic.continuing) chooseAutoContinuation (false); // a list choice starts over
        chooseAutoPlanForNextRun (plan);
    }
    void selectAutoResumeFromMenu()
    {
        if (autoResumeInMenu()) chooseAutoContinuation (true);
        else changedMeasureChoice();
    }
private:
    std::uint8_t autoPlanChoice = 0;
    std::array<int, 2> autoPlanListMinutes {};
    void chooseAutoContinuation (bool resume)
    {
        if (! autoPresented() || autoChoicePending()) return changedMeasureChoice();
        if (onAutoContinuationChosen) onAutoContinuationChosen (resume);
        layoutPlanControls (bodyArea, true);
        repaint (bodyArea);
    }
    void chooseAutoPlanForNextRun (std::uint8_t plan)
    {
        if (! autoPresented() || autoChoicePending() || plan > 1u) return changedMeasureChoice();
        if (plan == autoPlanChoice) return;
        autoPlanChoice = plan;
        measurement.autoQuickPlan = plan == 0; // visual preview only
        if (onAutoPlanChanged) onAutoPlanChanged (autoPlanChoice);
        layoutPlanControls (bodyArea, true);
        repaint (bodyArea);
    }
#include "MeasureAutoPlanChoice.h"
    void layoutPlanControls (juce::Rectangle<int> body, bool available)
    {
        if (role != Role::post) return;
        const juce::ScopeGuard answers { [this, body] { layoutAskControls (body); } };
        measurement.signalExtraFooter = 0;
        const bool autoVisible = available && autoPresented();
        const bool planPage = available && measureResponsePresented() && ! measureDisclosureBlocked
            && ! measureAbSelected() && (! hasSelectedPlan() || measurement.signal.viewingPlan);
        const bool signalVisible = planPage && hasSelectedPlan();
        const auto content = measureContent (body);
        const measure_face::MeasureLayout standardLayout (content);
        const auto layout = signalVisible ? standardLayout.compactSelectedSignalPlan() : standardLayout;
        const int pages = resultPages (body);
        measurement.page = juce::jlimit (0, pages - 1, measurement.page);
        resultSurface.setBounds (content);
        resultSurface.setVisible (autoVisible);
        resultSurface.updateKeyboardSurface();
        measurement.autoChoiceWidth = measurement.autoRunExtra = 0;
        for (auto* b : { &runAuto, &stopAuto, &autoResume, &autoQuick, &autoFull, &resultMode, &nextResultPage, &lockPlan, &repeatPlan, &changePlan,
                         &changeWave, &changeFrequency, &changeLevel })
        {
            b->setPresentationContext (presentationContext());
            b->setVisible (false);
        }
        auto row = body.reduced (8).removeFromTop (26);
        row.removeFromRight (measure_face::modeControlWidth (row.getWidth()));
        const auto show = [] (juce::Button& b, juce::Rectangle<int> box) {
            if (box.getWidth() < 8 || box.getHeight() < 4) return;
            b.setBounds (box.reduced (2, 1));
            b.setVisible (true);
        };
        if (autoVisible)
        {
            const auto strip = measure_face::AutoActionStrip (row, false, measurement.resultsRoom);
            // Nothing can be running while the buffer is unchosen: its button takes Stop's room too, and
            // as much more as its whole word needs. Save result, View results, QUICK and FULL then stand after it.
            const bool ask = deviceBufferAsked();
            const auto joined = strip.run.getUnion (strip.stop);
            measurement.autoRunExtra = ! ask ? 0 : juce::jlimit (0, juce::jmax (0, row.getRight() - joined.getRight() - measurement.resultsRoom
                    - (row.getWidth() >= 440 && acceptsMeasureFilePresentation (measureFileToken) ? 102 : 0)),
                measure_face::signalButtonWidth (presentationContext(), runAuto.getButtonText(), 0) + 4 - joined.getWidth());
            show (runAuto, ask ? joined.withWidth (joined.getWidth() + measurement.autoRunExtra) : strip.run);
            if (! ask) show (stopAuto, strip.stop);
            showAutoPlanChoice (row);
            if (pages > 1)
            {
                const auto pageCount = juce::String (measurement.page + 1) + " / " + juce::String (pages);
                const auto nextPage = (measurement.page + 1) % pages;
                const bool nextIsDetail = nextPage * layout.pageSize() >= 6;
                const bool fromDetailToOverview = measurement.page * layout.pageSize() >= 6 && nextPage == 0;
                const bool jp = i18n::current() == i18n::Language::japanese;
                const auto nextName = nextIsDetail ? (jp ? juce::String::fromUTF8 (u8"詳細") : juce::String ("Details"))
                    : fromDetailToOverview ? (jp ? juce::String::fromUTF8 (u8"概要") : juce::String ("Overview"))
                    : pageCount + "  >";
                nextResultPage.setButtonText (nextName);
                nextResultPage.setTitle (pageCount + "  " + nextName);
                nextResultPage.setTooltip (pageCount + "  " + nextName);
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
            const auto toggleWidth = signalVisible
                ? measure_face::signalButtonWidth (presentationContext(), resultMode.getButtonText(), 64) : 106;
            show (resultMode, layout.controls.withLeft (layout.controls.getRight() - toggleWidth));
            const auto& sig = measurement.signal;
            if (! sig.viewingPlan && sig.hasPages())
            {
                nextResultPage.setButtonText (juce::String (int (sig.response.page) + 1) + " / " + juce::String (int (sig.responsePages())) + "  >");
                nextResultPage.setTitle (nextResultPage.getButtonText());
                nextResultPage.setTooltip (nextResultPage.getButtonText());
                show (nextResultPage, layout.controls.withTrimmedRight (106).withLeft (layout.controls.getRight() - 210));
            }
        }
        const auto families = measure_face::offeredFamilies (measurement.signal);
        for (int i = 0; i < 8; ++i)
        {
            auto& button = familyButtons[std::size_t (i)];
            if (! button) continue;
            button->setVisible (false);
            if (! signalVisible || selectedSignal().passive() || i >= families.size()) continue;
            const auto name = families[i];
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
        // While SIGNAL asks for the device buffer, that button takes this room: one next step at a time.
        if (planPage && ! deviceBufferAsked() && ! (hasSelectedPlan() && selectedSignal().passive()))
        {
            const auto actionable = std::any_of (measurement.signal.plans.begin(), measurement.signal.plans.end(),
                [] (const auto& plan) { return plan.usable() && ! plan.passive(); });
            changePlan.setTitle (i18n::tr ("Choose a SIGNAL plan"));
            const bool canChoosePlan = actionable && (! hasSelectedPlan() || ! selectedSignal().locked);
            const auto cannotChoosePlan = i18n::tr (hasSelectedPlan() && selectedSignal().locked ? "Unlock the plan to edit"
                : "No SIGNAL plan is ready. Check PRE and POST and keep the DAW stopped.");
            const auto planHelp = canChoosePlan
                ? i18n::tr ("Choose which measurement SIGNAL will run. Selecting a plan does not start it.") : cannotChoosePlan;
            changePlan.setDescription (planHelp);
            changePlan.setTooltip (planHelp);
            unavailable::set (changePlan, canChoosePlan, cannotChoosePlan);
            if (acceptsMeasureFilePresentation (measureFileToken))
            {
                const auto slots = measure_face::signalDoneControls (body, layout, presentationContext(),
                                                                   measureAbPresented, true, measurement.resultsRoom);
                const auto strip = body.reduced (8).removeFromTop (26);
                show (changePlan, strip.withX (strip.getX() + slots.planX).withWidth (slots.planWidth));
            }
            else show (changePlan, measure_face::signalPlanAction (body, layout).translated (
                measure_face::signalPlanUsesHeader (body.reduced (8).getWidth()) ? 0 : measurement.resultsRoom, 0));
        }
        if (! signalVisible || selectedSignal().passive()) return;
        const auto& s = selectedSignal();
        const auto& step = s.segments[s.focus];
        auto bottom = layout.controls;
        const auto repeatWidth = juce::jmax (
            measure_face::signalButtonWidth (presentationContext(), repeatPlan.getButtonText(), 132),
            measure_face::signalButtonWidth (presentationContext(), i18n::tr ("Start measurement"), 132));
        // The short control remains LOCK; describe what it fixes, not a safety confirmation.
        const auto lockHelp = i18n::current() == i18n::Language::japanese
            ? juce::String::fromUTF8 (u8"試験音の計画を固定・編集できるように切り替えます。")
            : juce::String ("Lock the test plan, or unlock it to edit.");
        lockPlan.setDescription (lockHelp);
        lockPlan.setTooltip (lockHelp);
        const auto sizes = measure_face::signalBottomSizes (bottom.getWidth(),
            repeatWidth,
            measure_face::signalButtonWidth (presentationContext(), lockPlan.getButtonText(), 58),
            resultMode.isVisible() ? measure_face::signalButtonWidth (presentationContext(), resultMode.getButtonText(), 64) : 0);
        if (sizes.split)
        {
            measurement.signalExtraFooter = bottom.getHeight();
            auto above = bottom.translated (0, -measurement.signalExtraFooter);
            if (resultMode.isVisible()) show (resultMode, above.removeFromRight (sizes.toggle));
            show (lockPlan, above.removeFromRight (sizes.lock));
            show (repeatPlan, bottom.removeFromRight (sizes.repeat));
            lockPlan.setToggleState (s.locked, juce::dontSendNotification);
            return;
        }
        bottom.removeFromRight (sizes.toggle);
        show (repeatPlan, bottom.removeFromRight (sizes.repeat));
        show (lockPlan, bottom.removeFromRight (sizes.lock));
        lockPlan.setToggleState (s.locked, juce::dontSendNotification);
        if (bottom.getWidth() < 300) return;
        changeFrequency.setButtonText (hypha::display_number::fixedAscii (step.hz, 1) + " Hz");
        changeLevel.setButtonText (hypha::display_number::withMinus (hypha::display_number::fixedAscii (step.peakDbfs, 1)) + " dBFS");
        const int width = bottom.getWidth() / 3;
        const auto waveCount=hypha::measure_plan_edit::waveChoices(s.family == "LEVEL",s.family == "LEVEL x FREQ");
        const auto hzCount=hypha::measure_plan_edit::frequencyChoices(step.wave == measure_face::Wave::sine, s.family == "LEVEL",s.family == "LEVEL x FREQ",s.sampleRate,step.frames);
        for (auto* b : { &changeWave, &changeFrequency, &changeLevel })
        {
            const int choices=b == &changeWave ? waveCount : b == &changeFrequency ? hzCount : 11;
            const auto reason=s.locked ? "Unlock the plan to edit" : b == &changeWave ? "No other waveform in this plan" : "No other frequency in this plan";
            unavailable::set (*b, hypha::measure_plan_edit::editOffered(s.locked,choices), reason);
            show (*b, bottom.removeFromLeft (width));
        }
    }
    void sendPreStop()
    {
        // During a handoff the meter can go blank. Address only the action that was pressed.
        const auto held = std::exchange (preStopPressed, 0);
        const auto action = held ? held : preTestSignalGeneration;
        if (action && onStopPreTestSignal && onStopPreTestSignal (action)) return;
        // Ended, or between two takes: this side cannot tell, so it does not say which.
        if (! measureDisclosureBlocked && onActionNotice)
            onActionNotice (i18n::tr ("Nothing to stop here now. If it continues, stop it on POST."));
    }
