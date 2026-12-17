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
        measure_face::MeasureLayout layout() const
        {
            return measure_face::MeasureLayout (getBounds()).inventory (owner.measurement.automatic.rows.size());
        }
        void updateTerrainHover (std::optional<measure_face::Dot> pointer)
        {
            const auto body = layout();
            const auto before = owner.measurement.terrainHoverPoint (body);
            owner.measurement.terrainHover = pointer;
            if (! (before == owner.measurement.terrainHoverPoint (body))) repaint();
        }
        void mouseEnter (const juce::MouseEvent& e) override { mouseMove (e); }
        void mouseMove (const juce::MouseEvent& e) override
        {
            updateTerrainHover (e.getEventRelativeTo (&owner).position);
        }
        void mouseExit (const juce::MouseEvent&) override { updateTerrainHover ({}); }
        void visibilityChanged() override
        {
            if (! isVisible()) updateTerrainHover ({});
        }
        void paint (juce::Graphics& g) override
        {
            // An independent overlay; never changes hit targets or plot pixels.
            const juce::Graphics::ScopedSaveState restore (g);
            g.setOrigin (-getX(), -getY());
            owner.measurement.paintTerrainHover (g, layout());
        }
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
            g.setColour (juce::Colour (0xffc9bba8));
            g.setFont (labelFont (labelFont (context, typography::TextRole::action), 14.f));
            text_style::drawText (g, getButtonText(), box, juce::Justification::centred, false);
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
        using Wave = measure_face::Wave;
        const auto allowsHz = [] (const auto& plan, double hz) {
            const auto& step = plan.segments[plan.focus];
            if (step.wave != Wave::sine || ! std::isfinite (hz) || hz <= 0.) return false;
            if (plan.family == "LEVEL") return hz <= plan.sampleRate * 0.45;
            if (plan.family != "LEVEL x FREQ" || hz >= plan.sampleRate * 0.45 || ! plan.sampleRate) return false;
            const auto cycles = hz * double (step.frames) / double (plan.sampleRate);
            return cycles >= 1. && std::abs (cycles - std::round (cycles)) <= 1e-9;
        };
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
            if (data.selection.family == "LEVEL" || data.selection.family == "LEVEL x FREQ")
                menu.addItem (1, "SINE", true, current.wave == Wave::sine);
            if (data.selection.family == "LEVEL")
                menu.addItem (4, "PINK", true, current.wave == Wave::pink);
        }
        else
        {
            int i = 0;
            for (auto n : values)
            {
                ++i;
                if (field == 1 && ! allowsHz (data.selection, n)) continue;
                menu.addItem (i, juce::String (n, 0) + (field == 1 ? " Hz" : " dBFS"), true,
                    std::abs (n - (field == 1 ? current.hz : current.peakDbfs)) < 0.00001);
            }
        }
        const auto revision = measureFileModeRevision;
        if (menu.getNumItems() < 2) return; // The current value remains visible; there is no choice.
        auto* anchor = field == 0 ? &changePlan : field == 1 ? &changeFrequency : field == 2 ? &changeLevel : &changeWave;
        juce::Component::SafePointer<View> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (anchor),
            [safe, revision, field, values, allowsHz] (int result) {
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
                        if (result == 4 && plan.family == "LEVEL") { step.wave = Wave::pink; step.hz = 0.; }
                        else if (result == 1 && (plan.family == "LEVEL" || plan.family == "LEVEL x FREQ"))
                        {
                            step.wave = Wave::sine;
                            if (! allowsHz (plan, step.hz)) step.hz = 1000.;
                            if (! allowsHz (plan, step.hz)) return;
                        }
                        else return;
                    }
                    else
                    {
                        if (index >= values.size()) return;
                        if (field == 1)
                        {
                            if (! allowsHz (plan, values[index])) return;
                            step.hz = values[index];
                        }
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
#include "MeasurePlanControlsLayout.h"
