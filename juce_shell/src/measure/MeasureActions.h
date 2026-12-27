// Included inside observatory::View. All state belongs to the message thread.
// No click on an observation is ever a request to play audio.
public:
    std::function<void()> onExpandMeasure;
    std::function<bool (measure_face::AutoSnapshot&, measure_face::SignalSnapshot&)> readProductSnapshots;
    void syncProductPanel (bool visible)
    {
        const bool entering = visible && ! wasProductVisible;
        wasProductVisible = visible;
        if (! visible) { preferredAutoResult = {}; offerSinceMs = 0; clearAutoBodyReturn(); clearCurrentAutoItem(); return; }
        if (entering && onExpandMeasure) onExpandMeasure();
        if (! readProductSnapshots || measureDisclosureBlocked) { clearCurrentAutoItem(); return; }
        measure_face::AutoSnapshot automatic;
        measure_face::SignalSnapshot signal;
        // A newly opened editor must receive the current confirmation prompt
        // even if the previous editor already read the same revision.
        automatic.revision = productSnapshotViewMode == displayedMeasureMode
            ? measurement.automatic.revision : UINT64_MAX;
        if (readProductSnapshots (automatic, signal))
        {
            productSnapshotViewMode = displayedMeasureMode;
            setAutoSnapshot (std::move (automatic));
            setSignalSnapshot (std::move (signal));
        }
        syncCurrentAutoItem();
    }
    #include "MeasureAutoComparisonView.h"
    #include "MeasureAutoBodyReturnView.h"
    #include "MeasureCurrentAutoItemView.h"
    #include "MeasureStartRequest.h"
    std::function<void (const measure_face::SignalSelection&)> onPlanChange;
#include "MeasurePathPresentation.inc"
    bool autoPresented() const noexcept
    {
        return measurePanelVisible() && ! measureDisclosureBlocked && displayedMeasureMode == 0;
    }
    bool hasSelectedPlan() const noexcept { return measurement.signal.selection.usable(); }
    const measure_face::SignalSelection& selectedSignal() const noexcept { return measurement.signal.selection; }

    void setAutoSnapshot (measure_face::AutoSnapshot next)
    {
        if (role != Role::post || measureDisclosureBlocked) return;
        if (next.run == measurement.automatic.run && next.revision < measurement.automatic.revision) return;
        if (next.run != measurement.automatic.run)
        {
            measurement.page = 0;
            if (selectedSignal().origin.valid() && selectedSignal().origin.run != next.run)
            {
                measurement.signal = {};
                ++measureFileModeRevision;
                setSignalControls (0, false);
                resized();
            }
        }
        // Keep the six summary slots stable even when only one family has arrived.
        // Retain drill-down entries behind them; never reuse a measurement for another family.
        measure_face::response_hero::nameLargestTone (next);
        if (! next.rows.empty())
        {
            std::vector<measure_face::InventoryEntry> rows;
            rows.reserve (next.rows.size() + 6);
            for (int i = 0; i < 6; ++i)
            {
                const auto key = measure_face::MeasureLayout::inventoryTitle (i);
                auto found = std::find_if (next.rows.begin(), next.rows.end(),
                                           [key] (const auto& row) { return row.title == key; });
                if (found == next.rows.end()) rows.push_back ({ key, {}, {}, {}, {} });
                else { rows.push_back (std::move (*found)); next.rows.erase (found); }
            }
            for (auto& row : next.rows) rows.push_back (std::move (row));
            next.rows = std::move (rows);
        }
        const bool bodyIncomplete = observeAutoBodyReturn (next);
        const bool timed = next.autoObservedRun == next.run && next.stage != measure_face::SessionStage::stopped; // a continued list times afresh
        measurement.autoEta.observe (timed ? next.run : 0, next.plannedLeftMs, juce::Time::getMillisecondCounterHiRes());
        measurement.automatic = std::move (next);
        refreshResultRecord();
        refreshPlanControls();
        if (bodyIncomplete && onActionNotice)
            onActionNotice (i18n::tr (measure_face::MeasureLayout::autoBodyIncomplete()) + " "
                          + i18n::tr (measure_face::MeasureLayout::autoBodyNoSavedResult()));
        if (autoPresented()) { layoutPlanControls (bodyArea, true); repaint (bodyArea); repaint (footerArea); }
    }
    void setSignalSnapshot (measure_face::SignalSnapshot next)
    {
        if (role != Role::post || measureDisclosureBlocked) return;
        if (next.selection.origin.valid() && next.selection.origin.run != measurement.automatic.run) return;
        if (next.selection.passive()) next.viewingPlan = false;
        if (next.takeRequested) forgetSignalRecord(); // the next measurement began
        // A card opens its measured result only when the currently returned
        // series really matches that exact chosen observation. No new request.
        if (preferredAutoResult.valid() && next.selection.origin == preferredAutoResult
            && next.selection.locked && ! next.selection.edited && ! next.takeRequested && ! next.takeInterrupted
            && ! next.results.empty() && next.results[next.resultIndex()].matches (next.selection)
            && next.results[next.resultIndex()].supportsPlot())
            next.viewingPlan = false;
        const auto same = [] (const auto& a, const auto& b) {
            return a.origin == b.origin && a.plan == b.plan && a.calibration == b.calibration
                && a.programDigest == b.programDigest && a.recipeCode == b.recipeCode
                && a.sampleRate == b.sampleRate && a.buffer == b.buffer && a.repeats == b.repeats
                && a.host == b.host && a.format == b.format && a.family == b.family
                && a.programDigest == b.programDigest && a.recipeCode == b.recipeCode
                && a.focus == b.focus && a.locked == b.locked && a.edited == b.edited
                && std::equal (a.segments.begin(), a.segments.end(), b.segments.begin(), b.segments.end(),
                    [] (const auto& x, const auto& y) {
                        return x.wave == y.wave && x.hz == y.hz && x.endHz == y.endHz
                            && x.peakDbfs == y.peakDbfs && x.channel == y.channel
                            && x.seed == y.seed && x.frames == y.frames;
                    });
        };
        const auto& old = measurement.signal; // a repeated poll must not break a press half done
        const auto sameResult = [] (const auto& a, const auto& b) {
            return a.origin == b.origin && a.plan == b.plan && a.revision == b.revision && a.trial == b.trial
                && a.qualified == b.qualified && a.metric == b.metric && a.focus == b.focus && a.row == b.row
                && a.loopCalibration == b.loopCalibration
                && a.unit == b.unit && a.reference == b.reference && a.band == b.band;
        };
        if (old.phaseComparison.has_value() == next.phaseComparison.has_value()
            && (! old.phaseComparison || same (*old.phaseComparison, *next.phaseComparison))
            && std::equal (old.results.begin(), old.results.end(), next.results.begin(), next.results.end(), sameResult)
            && old.standaloneReceipt == next.standaloneReceipt && old.receiptWords == next.receiptWords
            && old.viewingPlan == next.viewingPlan && same (old.selection, next.selection)
            && std::equal (old.plans.begin(), old.plans.end(), next.plans.begin(), next.plans.end(), same))
        {
            if (measurement.signal.status != next.status || measurement.signal.takeInterrupted != next.takeInterrupted || measurement.signal.endCause != next.endCause)
            {
                measurement.signal.status = std::move (next.status);
                measurement.signal.takeInterrupted = next.takeInterrupted;
                measurement.signal.endCause = next.endCause; measurement.signal.endChannels = next.endChannels;
                refreshPlanControls();
                repaint (bodyArea);
            }
            return;
        }
        measurement.signal = std::move (next);
        ++measureFileModeRevision;
        setMeasureFilePresentation (0);
        setSignalControls (0, false), refreshResultRecord(); // re-prepare the exact new plan
        resized();
        repaint (bodyArea);
    }
    bool selectResult (measure_face::PointId id)
    {
        if (autoPresented() && refuseBusyMeasureSwitch()) return false;
        if (! autoPresented() || ! measurement.selectResult (id))
        {
            changedMeasureChoice();
            return false;
        }
        preferredAutoResult = id;
        if (selectedSignal().passive()) measurement.signal.viewingPlan = false;
        adoptMeasureChoice (2);
        describeAutoReturn();
        if (onPlanChange) onPlanChange (measurement.signal.selection);
        return true;
    }
private:
    measure_face::MeasurePresentation measurement;
    std::uint8_t productSnapshotViewMode = 255u;
    measure_face::PointId preferredAutoResult {}; // local display preference, never a request
    bool signalReady {}, wasProductVisible {};
#include "ResultInventorySurface.h"
    // Family identifiers stay fixed; the SIGNAL labels are localized on layout.
    struct FamilyTab final : juce::TextButton
    {
        explicit FamilyTab (const juce::String& text) : juce::TextButton (text) {}
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            const auto box = getLocalBounds();
            if (isEnabled() && (over || down || hasKeyboardFocus (true)))
            {
                g.setColour (juce::Colour (0xff69d9de).withAlpha (0.13f));
                g.fillRoundedRectangle (box.toFloat(), 3.f);
            }
            // A family with no other plan cannot be chosen: its word is quiet. The shown one stays bright.
            g.setColour (isEnabled() || getToggleState() ? juce::Colour (0xffc9bba8) : COL_MUTED);
            g.setFont (labelFont (labelFont (context, typography::TextRole::action), 14.f));
            text_style::drawLines (g, getButtonText(), box.reduced (2, 0), juce::Justification::centred, 2);
            if (getToggleState())
            {
                g.setColour (juce::Colour (0xffedcf96));
                g.fillRect (box.getCentreX() - 17, box.getBottom() - 2, 34, 1);
            }
        }
        presentation::Context context = presentation::defaultContext();
    };
    std::array<std::unique_ptr<FamilyTab>, 8> familyButtons;
    Button resultMode { "RESULT", false };
    bool hasResultSeries() const
    {
        const auto& s = measurement.signal;
        if (s.phaseComparison) return s.hasPhasePair();
        return ! s.results.empty() && s.results[s.resultIndex()].matches (s.selection)
            && s.results[s.resultIndex()].supportsPlot();
    }
    Button runAuto { "AUTO MEASURE", false }, stopAuto { "Stop", false };
    Button nextResultPage { "More", true }, changePlan { "PLAN", false };
    Button lockPlan { "LOCK", false }, repeatPlan { "REMEASURE", false };
    Button changeFrequency { "Hz", false }, changeLevel { "dBFS", false }, changeWave { "WAVE", false };
    struct RequestStamp { std::uint64_t generation {}, revision {}; };
    std::optional<RequestStamp> autoStamp, repeatStamp;
    RequestStamp offer;
    double offerSinceMs {}, offerLastMs {};
    std::uint64_t lastGuidance {};
    // This is a display interval, not a substitute for callback time,
    // silence, a POST mute receipt, or the user's new press.
    bool offerVisible (bool automatic) const
    {
        const auto& button = automatic ? runAuto : repeatPlan;
        return wasProductVisible && isShowing() && button.isShowing() && ! button.getBounds().isEmpty()
            && (automatic ? autoPresented() : measureResponsePresented() && ! measureAbSelected()
                                               && hasSelectedPlan() && ! selectedSignal().passive());
    }
    bool offerMature (bool automatic) const
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        return offerSinceMs > 0 && offer.generation == signalGeneration && offer.revision == measureFileModeRevision
            && now >= offerLastMs && now - offerLastMs < 250.0 && now - offerSinceMs >= 1000.0
            && offerVisible (automatic);
    }
    void observeOffer (bool ready)
    {
        if (! ready || ! offerVisible (autoPresented())) { offerSinceMs = 0; return; }
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (offerSinceMs <= 0 || offer.generation != signalGeneration || offer.revision != measureFileModeRevision
            || now < offerLastMs || now - offerLastMs >= 250.0)
        {
            offer = { signalGeneration, measureFileModeRevision };
            offerSinceMs = now;
        }
        offerLastMs = now;
    }
    void changedMeasureChoice()
    {
        if (! measureDisclosureBlocked && onActionNotice)
            onActionNotice (i18n::tr ("The choice changed. Press again."));
    }
    void changingMeasureMode()
    {
        const auto& status = autoPresented() ? measurement.automatic.status : measurement.signal.status;
        if (! measureDisclosureBlocked && onActionNotice && measure_face::asksAfterQuiet (measure_face::stepWords (status)))
            onActionNotice (i18n::tr ("Mode changed. Start the checks again."));
    }
    void adoptMeasureChoice (std::uint8_t mode)
    {
        restoreMeasureMode (mode);
        if (onMeasureModeChanged) onMeasureModeChanged (mode);
    }
    void attachPlanControls()
    {
        addChildComponent (resultSurface);
        int focusOrder = 42; // after the fixed level/measure and mode selectors
        const auto attach = [this, &focusOrder] (juce::Button& b, const char* id) {
            b.setComponentID (id);
            b.setWantsKeyboardFocus (true);
            b.setExplicitFocusOrder (++focusOrder);
            b.setMouseCursor (juce::MouseCursor::PointingHandCursor);
            addChildComponent (b);
        };
        for (int i = 0; i < 8; ++i)
        {
            auto& button = familyButtons[std::size_t (i)];
            button = std::make_unique<FamilyTab> (juce::String());
            attach (*button, ("measure-family-" + juce::String (i)).toRawUTF8());
            button->onClick = [this, i] {
                if (! measureResponsePresented() || measureDisclosureBlocked || measureAbSelected()
                    || ! familyButtons[std::size_t (i)]->isVisible() || ! measurement.signal.viewingPlan
                    || selectedSignal().locked || selectedSignal().passive()) return changedMeasureChoice();
                const auto families = measure_face::offeredFamilies (measurement.signal);
                if (i >= families.size()) return changedMeasureChoice();
                const auto family = families[i];
                for (const auto& plan : measurement.signal.plans)
                    if (plan.usable() && ! plan.passive() && plan.family == family)
                    {
                        measurement.signal.selection = plan;
                        updateSelectedPlan();
                        return;
                    }
                changedMeasureChoice();
            };
        }
        attach (resultMode, "measure-series");
        resultMode.onClick = [this] {
            if (! measureResponsePresented() || measureDisclosureBlocked || measureAbSelected() || ! resultMode.isVisible()
                || selectedSignal().passive() || ! hasResultSeries()) return changedMeasureChoice();
            preferredAutoResult = {};
            ++measureFileModeRevision;
            measurement.signal.viewingPlan = ! measurement.signal.viewingPlan;
            layoutPlanControls (bodyArea, true);
            repaint (bodyArea);
        };
        attach (runAuto, "measure-auto-run");
        attach (stopAuto, "measure-auto-stop");
        attachAutoPlanChoice (attach);
        runAuto.setPrimary (true);
        repeatPlan.setPrimary (true); // each page has one of these; a result to save takes the gold from it
        attach (nextResultPage, "measure-results-next");
        attach (changePlan, "measure-plan");
        changePlan.setExplicitFocusOrder (41); // first action within the SIGNAL plan page
        attach (changeWave, "measure-wave");
        attach (changeFrequency, "measure-hz");
        attach (changeLevel, "measure-dbfs");
        attach (lockPlan, "measure-lock");
        attach (repeatPlan, "measure-repeat");
#include "MeasurePressActions.h"
        stopAuto.onStateChange = [this] { noteStopPress (stopAuto, autoStopHeld); };
        stopAuto.onClick = [this] { clearAutoBodyReturn(); sendStop (autoStopHeld); };
        nextResultPage.onClick = [this] {
            if (! nextResultPage.isVisible()) return changedMeasureChoice();
            auto& sig = measurement.signal;
            if (measureResponsePresented() && ! measureDisclosureBlocked && ! measureAbSelected()
                && ! sig.viewingPlan && sig.hasPages())
            {
                sig.response.page = (sig.response.page + 1) % sig.responsePages();
                layoutPlanControls (bodyArea, true);
                repaint (bodyArea);
                return;
            }
            if (! autoPresented() || resultPages (bodyArea) <= 1) return changedMeasureChoice();
            measurement.page = (measurement.page + 1) % resultPages (bodyArea);
            layoutPlanControls (bodyArea, true);
            repaint (bodyArea);
        };
        lockPlan.onClick = [this] {
            if (! measureResponsePresented() || measureDisclosureBlocked || ! hasSelectedPlan()
                || measureAbSelected() || ! lockPlan.isVisible()) return changedMeasureChoice();
            auto& plan = measurement.signal.selection;
            if (plan.passive()) return changedMeasureChoice();
            plan.locked = ! plan.locked;
            updateSelectedPlan();
        };
        changePlan.onClick = [this] { choosePlanValue (0); };
        changeFrequency.onClick = [this] { choosePlanValue (1); };
        changeLevel.onClick = [this] { choosePlanValue (2); };
        changeWave.onClick = [this] { choosePlanValue (3); };
        refreshPlanControls();
    }
    void updateSelectedPlan()
    {
        preferredAutoResult = {};
        ++measureFileModeRevision;
        measurement.signal.standaloneReceipt = 0, measurement.signal.receiptWords.clear(), measurement.signal.loudness.reset(); // the copy is already held
        setMeasureFilePresentation (0);
        setSignalControls (0, false);
        measurement.signal.viewingPlan = true;
        resized();
        repaint (bodyArea);
        if (onPlanChange) onPlanChange (selectedSignal());
    }
    void choosePlanValue (int field)
    {
        if (! measureResponsePresented() || measureDisclosureBlocked || measureAbSelected()
            || (hasSelectedPlan() && (selectedSignal().locked || selectedSignal().passive()))
            || (field != 0 && ! hasSelectedPlan())
            || measure_face::twoPressFace (measurement, false) != measure_face::TwoPressFace::none)
            return changedMeasureChoice();
        juce::PopupMenu menu;
        menu.setLookAndFeel (&hypha::kirin_popup::appearance());
        auto& data = measurement.signal;
        using Wave = measure_face::Wave;
        const auto allowsHz = [] (const auto& plan, double hz) {
            const auto& step = plan.segments[plan.focus];
            return hypha::measure_plan_edit::allowsHz(step.wave == Wave::sine,
                plan.family == "LEVEL", plan.family == "LEVEL x FREQ", plan.sampleRate, step.frames, hz);
        };
        const std::vector<double> freqs (hypha::measure_plan_edit::frequencies.begin(),
                                         hypha::measure_plan_edit::frequencies.end());
        const std::vector<double> peaks { -60, -48, -36, -30, -24, -18, -12, -9, -6, -3, 0 };
        const auto& values = field == 1 ? freqs : peaks;
        int initial = 0;
        if (field == 0)
        {
            int i = 0;
            for (const auto& plan : data.plans)
            {
                ++i;
                if (! plan.usable() || plan.passive()) continue;
                const bool current = plan.plan == data.selection.plan;
                menu.addItem (i, measure_face::MeasureLayout::displayFamily (plan.family), true, current);
                if (current || initial == 0) initial = i;
            }
        }
        else if (field == 3)
        {
            const auto& current = data.selection.segments[data.selection.focus];
            if (data.selection.family == "LEVEL" || data.selection.family == "LEVEL x FREQ")
                menu.addItem (1, "SINE", true, current.wave == Wave::sine);
            if (data.selection.family == "LEVEL")
                menu.addItem (4, "PINK", true, current.wave == Wave::pink);
        }
        else
        {
            const auto& current = data.selection.segments[data.selection.focus];
            int i = 0;
            for (auto n : values)
            {
                ++i;
                if (field == 1 && ! allowsHz (data.selection, n)) continue;
                menu.addItem (i, hypha::display_number::withMinus (hypha::display_number::fixedAscii (n, 0)) + (field == 1 ? " Hz" : " dBFS"), true,
                    std::abs (n - (field == 1 ? current.hz : current.peakDbfs)) < 0.00001);
            }
        }
        const auto revision = measureFileModeRevision;
        if (menu.getNumItems() < (field == 0 ? 1 : 2))
        {
            if (onActionNotice) onActionNotice (i18n::tr (field == 1 ? "No other frequency in this plan"
                : field == 3 ? "No other waveform in this plan" : "No other plan"));
            return;
        }
        auto* anchor = field == 0 ? &changePlan : field == 1 ? &changeFrequency : field == 2 ? &changeLevel : &changeWave;
        juce::Component::SafePointer<View> safe (this);
        auto options = juce::PopupMenu::Options().withTargetComponent (anchor);
        if (initial > 0) options = options.withInitiallySelectedItem (initial).withItemThatMustBeVisible (initial);
        const bool wasFocused = anchor->hasKeyboardFocus (false);
        juce::Component::SafePointer<juce::Component> focusAnchor (anchor);
        menu.showMenuAsync (options,
            [safe, focusAnchor, wasFocused, revision, field, values, allowsHz] (int result) {
                if (! safe || safe->measureDisclosureBlocked) return;
                if (safe->measureFileModeRevision != revision
                    || ! safe->measureResponsePresented() || safe->measureAbSelected()
                    || (field != 0 && ! safe->hasSelectedPlan())
                    || measure_face::twoPressFace (safe->measurement, false) != measure_face::TwoPressFace::none)
                {
                    if (result > 0) safe->changedMeasureChoice();
                    return;
                }
                if (result <= 0)
                {
                    if (auto* target = focusAnchor.getComponent(); wasFocused && target
                        && target->isShowing() && target->isEnabled() && target->getPeer()
                        && target->getPeer()->isFocused() && juce::Component::getCurrentlyFocusedComponent() == nullptr)
                        target->grabKeyboardFocus();
                    return;
                }
                auto& signal = safe->measurement.signal;
                auto plan = signal.selection;
                if (safe->hasSelectedPlan() && (plan.locked || plan.passive())) return safe->changedMeasureChoice();
                const auto index = std::size_t (result - 1);
                if (field == 0)
                {
                    if (index >= signal.plans.size() || ! signal.plans[index].usable() || signal.plans[index].passive()) return safe->changedMeasureChoice();
                    plan = signal.plans[index];
                }
                else
                {
                    auto& step = plan.segments[plan.focus];
                    if (field == 3)
                    {
                        if (result == 4 && plan.family == "LEVEL") { step.wave = Wave::pink; step.hz = 0.; }
                        else if (result == 1 && (plan.family == "LEVEL" || plan.family == "LEVEL x FREQ"))
                        {
                            step.wave = Wave::sine;
                            if (! allowsHz (plan, step.hz)) step.hz = 1000.;
                            if (! allowsHz (plan, step.hz)) return safe->changedMeasureChoice();
                        }
                        else return safe->changedMeasureChoice();
                    }
                    else
                    {
                        if (index >= values.size()) return safe->changedMeasureChoice();
                        if (field == 1)
                        {
                            if (! allowsHz (plan, values[index])) return safe->changedMeasureChoice();
                            step.hz = values[index];
                        }
                        else step.peakDbfs = values[index];
                    }
                    plan.edited = true;
                }
                signal.selection = std::move (plan);
                safe->updateSelectedPlan();
            });
    }
    // The area under the action row. In AUTO a Start reason too long for that row takes its own band first.
    juce::Rectangle<int> measureContent (juce::Rectangle<int> body) const
    {
        auto content = measure_face::MeasureLayout::content (body);
        if (autoPresented())
            content.removeFromTop (measure_face::autoReasonBand (presentationContext(), measurement, body, measureFileToken != 0));
        return content;
    }
    int resultPages (juce::Rectangle<int> body) const
    {
        const auto rows = measurement.automatic.rows.size();
        const measure_face::MeasureLayout layout (measureContent (body));
        const auto perPage = autoPresented() ? layout.inventory (rows).pageSize() : layout.pageSize();
        return juce::jmax (1, (int (rows) + perPage - 1) / perPage);
    }
    bool measureBusy() const
    {
        // A fresh, authorised stage may require a second explicit press.
        // Never turn a snapshot change into an implicit request.
        const auto& state = measurement.automatic;
        return state.hiddenForeignBusy || (measurement.active()
            && ! (state.stage == measure_face::SessionStage::preparing
                  && (state.status == "PRESS" || state.status.startsWith ("PRESS "))));
    }
#include "MeasurePlanControlsLayout.h"
