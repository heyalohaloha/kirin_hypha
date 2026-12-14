// Included inside observatory::View. All state belongs to the message thread.
// No click on an observation is ever a request to play audio.
public:
    std::function<void()> onExpandMeasure;
    std::function<bool (measure_face::AutoSnapshot&, measure_face::SignalSnapshot&)> readProductSnapshots;
    void syncProductPanel (bool visible)
    {
        const bool entering = visible && ! wasProductVisible;
        wasProductVisible = visible;
        if (! visible) { offerSinceMs = 0; return; }
        if (entering && onExpandMeasure) onExpandMeasure();
        if (! readProductSnapshots || measureDisclosureBlocked) return;
        measure_face::AutoSnapshot automatic;
        measure_face::SignalSnapshot signal;
        // A newly opened editor must receive a still-pending body prompt
        // even if the previous editor already read the same revision.
        automatic.revision = measurement.automatic.revision;
        if (readProductSnapshots (automatic, signal))
        {
            setAutoSnapshot (std::move (automatic));
            setSignalSnapshot (std::move (signal));
        }
    }
    std::function<bool (const measure_face::ProductRequest&)> onMeasureRequest;
    std::function<void (const measure_face::SignalSelection&)> onPlanChange;
    juce::String pathBlock, controlBlock;
    void setMeasurePath (bool live, bool playing, bool paired)
    {
        pathBlock = ! paired ? "BLOCKED PAIR" : ! live ? "BLOCKED CLOCK"
                  : playing ? "BLOCKED PLAYING" : "BLOCKED ADMISSION";
        const auto state = i18n::tr (! live ? "DAW: NO CLOCK" : playing ? "DAW: PLAYING" : "DAW: STOPPED")
                          + "    " + i18n::tr (paired ? "PRE: PAIRED" : "PRE: NOT PAIRED");
        if (state == measurement.pathState) return;
        measurement.pathState = state;
        repaint (bodyArea);
    }
    bool autoPresented() const noexcept
    {
        return measurePanelVisible() && ! measureDisclosureBlocked && displayedMeasureMode == 0;
    }
    bool hasSelectedPlan() const noexcept { return measurement.signal.selection.usable(); }
    const measure_face::SignalSelection& selectedSignal() const noexcept { return measurement.signal.selection; }

    // Bind both product entry points to one currently visible offer. In
    // particular the legacy no-plan menu cannot act on a hidden selection.
    bool canRequestProductStart (bool automatic, std::uint64_t generation, std::uint64_t revision) const
    {
        return onMeasureRequest && onSignalRequest && generation && generation == signalGeneration
            && revision == measureFileModeRevision && ! measureDisclosureBlocked && signalReady && ! measureBusy()
            && offerMature (automatic)
            && (automatic ? autoPresented() : measureResponsePresented() && hasSelectedPlan()
                                               && ! selectedSignal().passive());
    }
    bool requestProductStart (bool automatic, std::uint64_t generation, std::uint64_t revision)
    {
        if (! canRequestProductStart (automatic, generation, revision)) return false;
        measure_face::ProductRequest request { generation, revision, automatic, std::nullopt };
        if (! automatic) request.signal = selectedSignal();
        signalReady = false;
        refreshPlanControls();
        return onMeasureRequest (request);
    }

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
        measurement.automatic = std::move (next);
        refreshPlanControls();
        if (autoPresented()) { layoutPlanControls (bodyArea, true); repaint (bodyArea); repaint (footerArea); }
    }
    void setSignalSnapshot (measure_face::SignalSnapshot next)
    {
        if (role != Role::post || measureDisclosureBlocked) return;
        if (next.selection.origin.valid() && next.selection.origin.run != measurement.automatic.run) return;
        if (next.selection.passive()) next.viewingPlan = false;
        // A repeated poll must not invalidate a press between mouse-down and mouse-up.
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
        const auto& old = measurement.signal;
        const auto sameResult = [] (const auto& a, const auto& b) {
            return a.origin == b.origin && a.plan == b.plan && a.revision == b.revision && a.trial == b.trial
                && a.qualified == b.qualified && a.metric == b.metric && a.focus == b.focus && a.row == b.row
                && a.loopCalibration == b.loopCalibration
                && a.unit == b.unit && a.reference == b.reference && a.band == b.band;
        };
        if (old.phaseComparison.has_value() == next.phaseComparison.has_value()
            && (! old.phaseComparison || same (*old.phaseComparison, *next.phaseComparison))
            && std::equal (old.results.begin(), old.results.end(), next.results.begin(), next.results.end(), sameResult)
            && old.viewingPlan == next.viewingPlan && same (old.selection, next.selection)
            && std::equal (old.plans.begin(), old.plans.end(), next.plans.begin(), next.plans.end(), same))
        {
            if (measurement.signal.status != next.status)
            {
                measurement.signal.status = std::move (next.status);
                repaint (bodyArea);
            }
            return;
        }
        measurement.signal = std::move (next);
        ++measureFileModeRevision;
        setMeasureFilePresentation (0);
        setSignalControls (0, false); // re-prepare the exact new plan
        resized();
        repaint (bodyArea);
    }
    bool selectResult (measure_face::PointId id)
    {
        if (! autoPresented() || ! measurement.selectResult (id)) return false;
        if (selectedSignal().passive()) measurement.signal.viewingPlan = false;
        adoptMeasureChoice (2);
        if (onPlanChange) onPlanChange (measurement.signal.selection);
        return true;
    }
private:
    measure_face::MeasurePresentation measurement;
    bool signalReady {}, wasProductVisible {};
    struct ResultSurface final : juce::Component
    {
        explicit ResultSurface (View& v) : owner (v) {}
        View& owner;
        std::optional<measure_face::PointId> down;
        std::uint64_t revision {};
        std::optional<measure_face::PointId> locate (const juce::MouseEvent& e)
        {
            return owner.measurement.hitTestResult (e.getEventRelativeTo (&owner).position,
                                                   measure_face::MeasureLayout (getBounds()).inventory (owner.measurement.automatic.rows.size()));
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            down = locate (e);
            revision = owner.measurement.automatic.revision;
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            const auto point = down;
            down.reset();
            if (point && revision == owner.measurement.automatic.revision && point == locate (e))
                owner.selectResult (*point);
        }
    } resultSurface { *this };
    // Product families are fixed technical identifiers in both languages.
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
            g.setColour (juce::Colour (0xffc9bba8));
            g.setFont (labelFont (context, typography::TextRole::action).withHeight (14.f));
            g.drawText (getButtonText(), box, juce::Justification::centred, false);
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
    std::optional<RequestStamp> autoStamp, repeatStamp, stopStamp;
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
    void adoptMeasureChoice (std::uint8_t mode)
    {
        restoreMeasureMode (mode);
        if (onMeasureModeChanged) onMeasureModeChanged (mode);
    }
    void attachPlanControls()
    {
        addChildComponent (resultSurface);
        const auto attach = [this] (juce::Button& b, const char* id) {
            b.setComponentID (id);
            b.setMouseCursor (juce::MouseCursor::PointingHandCursor);
            addChildComponent (b);
        };
        for (int i = 0; i < 8; ++i)
        {
            auto& button = familyButtons[std::size_t (i)];
            button = std::make_unique<FamilyTab> (measure_face::MeasureLayout::displayFamily (
                measure_face::MeasureLayout::familyAt (i)));
            attach (*button, ("measure-family-" + juce::String (i)).toRawUTF8());
            button->onClick = [this, i] {
                if (! measureResponsePresented() || measureDisclosureBlocked || measureAbSelected()
                    || ! measurement.signal.viewingPlan || selectedSignal().locked || selectedSignal().passive()) return;
                for (const auto& plan : measurement.signal.plans)
                    if (plan.usable() && ! plan.passive() && plan.family == measure_face::MeasureLayout::familyAt (i))
                    {
                        measurement.signal.selection = plan;
                        updateSelectedPlan();
                        return;
                    }
            };
        }
        attach (resultMode, "measure-series");
        resultMode.onClick = [this] {
            if (! measureResponsePresented() || measureDisclosureBlocked || measureAbSelected() || selectedSignal().passive() || ! hasResultSeries()) return;
            ++measureFileModeRevision;
            measurement.signal.viewingPlan = ! measurement.signal.viewingPlan;
            layoutPlanControls (bodyArea, true);
            repaint (bodyArea);
        };
        attach (runAuto, "measure-auto-run");
        attach (stopAuto, "measure-auto-stop");
        stopAuto.setColour (juce::TextButton::textColourOffId, juce::Colour { 0xffedcf96 });
        attach (nextResultPage, "measure-results-next");
        attach (changePlan, "measure-plan");
        attach (changeWave, "measure-wave");
        attach (changeFrequency, "measure-hz");
        attach (changeLevel, "measure-dbfs");
        attach (lockPlan, "measure-lock");
        attach (repeatPlan, "measure-repeat");
        const auto bind = [this] (Button& b, std::optional<RequestStamp>& stamp, bool automatic, bool stop)
        {
            b.onStateChange = [this, &b, &stamp] {
                if (b.isDown()) stamp = RequestStamp { signalGeneration, measureFileModeRevision };
            };
            b.onClick = [this, &b, &stamp, automatic, stop] {
                const auto offered = stamp.value_or (RequestStamp { signalGeneration, measureFileModeRevision });
                stamp.reset();
                if (! b.isVisible() || ! b.isEnabled() || ! measurePanelVisible()
                    || offered.generation == 0 || offered.generation != signalGeneration) return;
                if (stop)
                {
                    if (onSignalRequest) onSignalRequest (false, offered.generation, offered.revision);
                    return;
                }
                if (! requestProductStart (automatic, offered.generation, offered.revision) && onActionNotice)
                    onActionNotice ("SIGNAL request not accepted");
            };
        };
        bind (runAuto, autoStamp, true, false);
        bind (repeatPlan, repeatStamp, false, false);
        bind (stopAuto, stopStamp, true, true);
        nextResultPage.onClick = [this] {
            auto& sig = measurement.signal;
            if (measureResponsePresented() && ! measureDisclosureBlocked && ! measureAbSelected()
                && ! sig.viewingPlan && sig.hasPages())
            {
                sig.response.page = (sig.response.page + 1) % sig.responsePages();
                layoutPlanControls (bodyArea, true);
                repaint (bodyArea);
                return;
            }
            if (! autoPresented()) return;
            measurement.page = (measurement.page + 1) % resultPages (bodyArea);
            layoutPlanControls (bodyArea, true);
            repaint (bodyArea);
        };
        lockPlan.onClick = [this] {
            if (! measureResponsePresented() || measureDisclosureBlocked || ! hasSelectedPlan()) return;
            auto& plan = measurement.signal.selection;
            if (plan.passive()) return;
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
        ++measureFileModeRevision;
        setMeasureFilePresentation (0);
        setSignalControls (0, false);
        measurement.signal.viewingPlan = true;
        resized();
        repaint (bodyArea);
        if (onPlanChange) onPlanChange (selectedSignal());
    }
    void choosePlanValue (int field)
    {
        if (! measureResponsePresented() || measureDisclosureBlocked || ! hasSelectedPlan()
            || selectedSignal().locked || selectedSignal().passive()) return;
        juce::PopupMenu menu;
        auto& data = measurement.signal;
        const auto& current = data.selection.segments[data.selection.focus];
        const std::vector<double> freqs { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
        const std::vector<double> peaks { -60, -48, -36, -30, -24, -18, -12, -9, -6, -3, 0 };
        const auto& values = field == 1 ? freqs : peaks;
        if (field == 0)
        {
            int i = 0;
            for (const auto& plan : data.plans)
            {
                ++i;
                if (plan.usable() && ! plan.passive()) menu.addItem (i, measure_face::MeasureLayout::displayFamily (plan.family), true, plan.plan == data.selection.plan);
            }
        }
        else if (field == 3)
        {
            int i = 0;
            for (auto name : { "SINE", "SWEEP", "2-TONE", "PINK" }) menu.addItem (++i, name);
        }
        else
        {
            int i = 0;
            for (auto n : values)
            {
                ++i;
                if (field == 1 && 2.0 * n >= data.selection.sampleRate) continue;
                menu.addItem (i, juce::String (n, 0) + (field == 1 ? " Hz" : " dBFS"), true,
                    std::abs (n - (field == 1 ? current.hz : current.peakDbfs)) < 0.00001);
            }
        }
        const auto revision = measureFileModeRevision;
        auto* anchor = field == 0 ? &changePlan : field == 1 ? &changeFrequency : field == 2 ? &changeLevel : &changeWave;
        juce::Component::SafePointer<View> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (anchor),
            [safe, revision, field, values] (int result) {
                if (! safe || result <= 0 || safe->measureFileModeRevision != revision || safe->measureDisclosureBlocked
                    || ! safe->measureResponsePresented() || ! safe->hasSelectedPlan()) return;
                auto& signal = safe->measurement.signal;
                auto& plan = signal.selection;
                if (plan.locked || plan.passive()) return;
                const auto index = std::size_t (result - 1);
                if (field == 0)
                {
                    if (index >= signal.plans.size() || ! signal.plans[index].usable() || signal.plans[index].passive()) return;
                    plan = signal.plans[index];
                }
                else
                {
                    auto& step = plan.segments[plan.focus];
                    if (field == 3)
                    {
                        if (result > 4) return;
                        step.wave = static_cast<measure_face::Wave> (index);
                    }
                    else
                    {
                        if (index >= values.size()) return;
                        if (field == 1) step.hz = values[index];
                        else step.peakDbfs = values[index];
                    }
                    plan.edited = true;
                }
                safe->updateSelectedPlan();
            });
    }
    int resultPages (juce::Rectangle<int> body) const
    {
        const measure_face::MeasureLayout layout (measure_face::MeasureLayout::content (body));
        return juce::jmax (1, (int (measurement.automatic.rows.size()) + layout.pageSize() - 1) / layout.pageSize());
    }
    bool measureBusy() const
    {
        // A fresh, authorised stage may require a second explicit press.
        // Never turn a snapshot change into an implicit request.
        const auto& state = measurement.automatic;
        return measurement.active()
            && ! (state.stage == measure_face::SessionStage::preparing
                  && (state.status == "PRESS" || state.status.startsWith ("PRESS ")));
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
        const bool noControl = controlBlock == "BLOCKED POST" || controlBlock == "BLOCKED MODE";
        const auto why = measure_face::MeasureLayout::blockText (
            noControl ? controlBlock : status.startsWith ("BLOCKED ") ? status : ! stopReady ? pathBlock
            : ! onMeasureRequest ? juce::String ("BLOCKED CONTROL")
            : measureBusy() ? juce::String ("BLOCKED PENDING") : controlBlock);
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
            show (runAuto, row.removeFromLeft (juce::jmin (160, row.getWidth() - 62)));
            show (stopAuto, row.removeFromLeft (62));
            if (pages > 1)
            {
                nextResultPage.setButtonText (juce::String (measurement.page + 1) + " / " + juce::String (pages) + "  >");
                show (nextResultPage, layout.controls.withRight (layout.rail.getRight()).withLeft (layout.rail.getX()));
            }
        }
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
