// Included inside observatory::View. The last result of SOUND, AUTO and SIGNAL, kept for
// "View results" until a new measurement of that kind begins. Display only: it starts nothing.
public:
    // Date, DAW, format, sample rate and buffer of the offered result, from the processor; SOUND
    // and token 0 go on with the pair (POST, PRE, PRE id, project, connection generation).
    std::function<juce::StringArray (std::uint64_t)> readResultContext;
    // The copies live in the processor, so closing the editor does not drop them.
    void keepResultsIn (std::shared_ptr<void>& slot)
    {
        if (slot == nullptr) slot = results;
        else results = std::static_pointer_cast<ResultRecords> (slot);
    }
    void forgetResultRecords()
    {
        for (auto& record : *results) record = {};
        closeResultSheet();
        placeResultsButton();
    }
    void forgetSignalRecord()
    {
        if (! (*results)[2].present) return;
        (*results)[2] = {};
        if (resultSheetMode == 2) closeResultSheet(); // the list of a reading that is being measured again
        placeResultsButton();
    }
    // The open list follows the pair and what can still be saved; a change reads it again.
    void refreshOpenResultSheet()
    {
        if (resultSheet == nullptr || ! resultSheet->isVisible()) return;
        const auto& record = (*results)[std::size_t (juce::jmin (2, int (displayedMeasureMode)))];
        if (! record.present) return closeResultSheet();
        const bool saveable = acceptsMeasureFilePresentation (measureFileToken)
            && (resultSheetMode != 1 || record.key == measureFileToken);
        const auto now = readResultContext ? readResultContext (0) : juce::StringArray();
        bool earlier = false;
        for (int i = 2; i < 5 && now.size() >= 10 && record.pair.size() >= 5; ++i)
            earlier = earlier || now[5 + i] != record.pair[i];
        // A SOUND reading that expired under the list says so, and the newer values that follow say they are newer.
        if (saveable != record.saveable || earlier != record.earlierPair)
            openResultSheet (record.reread || (resultSheetMode == 1 && ! saveable), true);
    }
    void refreshResultRecord()
    {
        if (role != Role::post || measureDisclosureBlocked) return;
        const auto mode = std::size_t (juce::jmin (2, int (displayedMeasureMode)));
        auto& record = (*results)[mode];
        const bool had = record.present;
        const auto said = record.status;
        const auto context = [this, &record] (std::uint64_t token) {
            if (token == 0 || ! readResultContext || ! record.context.isEmpty()) return;
            auto next = readResultContext (token);
            if (next.isEmpty()) return;
            if (record.pair.isEmpty() && next.size() >= 10) record.pair.addArray (next, 5, 5);
            record.context = std::move (next);
        };
        if (mode == 0)
        {
            const auto& a = measurement.automatic;
            using Stage = measure_face::SessionStage;
            if (a.stage == Stage::measuring || a.stage == Stage::refining || a.stage == Stage::history) record = {};
            else if (a.run != 0 && a.measured > 0 && ! a.rows.empty() && ! a.hiddenForeignResult
                     && a.stage != Stage::preparing)
            {
                if (record.key != a.run) record = {};
                if (! record.present || record.revision != a.revision || record.automatic.stage != a.stage
                    || record.automatic.endCause != a.endCause)
                    record.automatic = a, record.pair = a.pair, record.context.clear();
                record.present = true, record.key = a.run, record.revision = a.revision;
                if (measureFileToken == a.fileToken) context (measureFileToken);
            }
        }
        else if (mode == 1)
        {
            if (lastSoundToken != 0 && lastAcceptedSoundPlot.count != 0)
            {
                if (record.key != lastSoundToken) record.context.clear(), record.pair.clear(), context (lastSoundToken);
                record.present = true, record.key = lastSoundToken;
                record.sound = lastAcceptedSoundPlot;
                record.status = showingFinishedSound ? i18n::tr ("MEASUREMENT COMPLETE") : juce::String();
            }
        }
        else
        {
            const auto& s = measurement.signal;
            const bool series = std::any_of (s.results.begin(), s.results.end(),
                                             [&s] (const auto& r) { return r.matches (s.selection); });
            // A measurement by itself can answer in words only (LEVEL x FREQ), with no series.
            // Guidance words are not an answer: the receipt's numbers, or words that read as numbers.
            const bool answered = s.standaloneReceipt != 0 && ! s.takeInterrupted
                && (s.receiptWords.isNotEmpty() || measure_face::signal_answer::read (s).has_value());
            if (s.takeRequested) record = {};
            else if (series || answered || s.loudness)
            {
                const auto key = series ? s.results.front().trial : s.standaloneReceipt;
                const auto revision = series ? s.results.front().revision : 0u;
                // Values and conditions are copied together, once. Editing the plan rewrites nothing.
                if (! record.present || record.key != key || record.revision != revision
                    || (key == 0 && record.signal.loudness != s.loudness))
                {
                    record = {};
                    record.present = true, record.key = key, record.revision = revision, record.signal = s;
                    record.pair = s.pair.isEmpty() ? measurement.automatic.pair : s.pair;
                    if (s.receiptWords.isNotEmpty()) record.signal.status = s.receiptWords;
                }
                // The stop, and its cause one poll later, belong to the same reading.
                if (s.takeInterrupted) record.signal.takeInterrupted = true;
                if (s.endCause != 0 && record.signal.endCause == 0)
                    record.signal.endCause = s.endCause, record.signal.endChannels = s.endChannels;
                if (measureFileToken != 0)
                {   // Only completion words describe the reading; they may arrive after the token.
                    context (measureFileToken);
                    const auto words = measureStatusCaption.upToFirstOccurrenceOf ("  ", false, false);
                    if (words == i18n::tr ("MEASUREMENT COMPLETE") || words == i18n::tr ("Partial result"))
                        record.status = words;
                }
            }
        }
        if (had && ! record.present && resultSheetMode == mode) closeResultSheet(); // measuring again
        if (had != record.present || said != record.status) placeResultsButton();
    }
    bool resultsOffered() const noexcept
    {
        return measurePanelVisible() && ! measureDisclosureBlocked && ! measureAbSelected()
            && (*results)[std::size_t (juce::jmin (2, int (displayedMeasureMode)))].present;
    }
    // Whether the SIGNAL reading on screen is a part of one: the list and the footer both ask this.
    bool signalResultPartial() const
    {
        const auto& record = (*results)[2];
        return record.present && (record.status == i18n::tr ("Partial result")
            || record.signal.takeInterrupted || record.signal.endCause != 0);
    }
    // While the SOUND list is on screen its reading is not replaced: the values shown and
    // the file Save result writes are one (sky45 5). 0 when nothing is held.
    std::uint64_t heldSoundResult() const noexcept
    {
        return resultSheet != nullptr && resultSheet->isVisible() && resultSheetMode == 1
            && displayedMeasureMode == 1 ? sheetSoundToken : 0;
    }
    // The open list's title row, where Save result and Close stand. Empty without a list.
    juce::Rectangle<int> resultSheetButtons() const
    {
        return resultSheet != nullptr && resultSheet->isVisible()
            ? resultSheet->getBounds().withHeight (40) : juce::Rectangle<int>();
    }
    // keepPlace: the list is already being read; its scroll position and the keyboard focus stay.
    void openResultSheet (bool reread = false, bool keepPlace = false)
    {
        if (! resultsOffered()) return;
        const auto mode = std::size_t (juce::jmin (2, int (displayedMeasureMode)));
        auto& record = (*results)[mode];
        const auto now = readResultContext ? readResultContext (0) : juce::StringArray();
        record.saveable = acceptsMeasureFilePresentation (measureFileToken)
            && (mode != 1 || record.key == measureFileToken);
        record.reread = reread;
        sheetSoundToken = mode == 1 && record.saveable ? record.key : 0;
        sheetFile = record.saveable ? measureFileToken : 0;
        if (mode == 0)
        {   // What can be done now, not what could when the reading was copied.
            const auto& live = measurement.automatic;
            // "Continue from here" only while it can continue and continuing is what the next press will do.
            const bool resumes = live.run == record.key && live.continuing;
            record.automatic.resumable = resumes && live.resumable;
            record.automatic.resumeOnRelease = resumes && live.resumeOnRelease;
            record.nextButton = runAuto.getButtonText();
            record.nextReady = runAuto.isEnabled();
            record.nextWhy = record.nextReady || measureBlockCode().isEmpty() ? juce::String()
                : i18n::tr (measure_face::MeasureLayout::blockText (measureCopyCode (measureBlockCode())));
        }
        else if (mode == 2)
        {
            if (signalResultPartial()) record.status = i18n::tr ("Partial result");
            // The button on screen that starts SIGNAL: the plan's own, or Start without a plan.
            // Over the result figure neither is there; PLAN leads back to it.
            const juce::Button* start = repeatPlan.isVisible() ? static_cast<const juce::Button*> (&repeatPlan)
                                      : signalStart.isVisible() ? &signalStart : nullptr;
            record.nextOpensPlan = start == nullptr && resultMode.isVisible() && ! measurement.signal.viewingPlan;
            if (record.nextOpensPlan) start = &resultMode;
            record.nextButton = start == nullptr ? juce::String() : i18n::tr (start->getButtonText());
            record.nextReady = start != nullptr && start->isEnabled();
            record.nextWhy = record.nextReady || measureBlockCode().isEmpty() ? juce::String()
                : i18n::tr (measure_face::MeasureLayout::blockText (measureCopyCode (measureBlockCode())));
        }
        record.earlierPair = false; // another PRE, project or connection generation since
        for (int i = 2; i < 5 && now.size() >= 10 && record.pair.size() >= 5; ++i)
            record.earlierPair = record.earlierPair || now[5 + i] != record.pair[i];
        if (resultSheet == nullptr)
        {
            resultSheet = std::make_unique<measure_face::ResultSheet>();
            resultSheet->onClose = [this] { closeResultSheet(); };
            // The panel's own Save result: the same request and the same notices.
            resultSheet->onSave = [this] { saveListed(); };
            addChildComponent (*resultSheet);
        }
        // A copy of the values at this press: later playback does not change what is being read.
        resultSheet->show (mode == 1 ? measure_face::soundResultSheet (record)
                           : mode == 2 ? measure_face::signalResultSheet (record)
                                       : measure_face::autoResultSheet (record), presentationContext(), record.saveable, keepPlace);
        resultSheetMode = std::uint8_t (mode);
        resultSheetOpen = true;
        placeResultSheet();
        if (! keepPlace) resultSheet->grabKeyboardFocus();
    }
    void closeResultSheet()
    {
        resultSheetOpen = false;
        if (resultSheet != nullptr) resultSheet->setVisible (false);
    }
private:
    // A result that was replaced under the list (SOUND expired, or MENU measured again) is not
    // saved unseen: the list is read again and says so, and the next press saves what it then shows.
    void saveListed()
    {
        if (! acceptsMeasureFilePresentation (sheetFile)) return openResultSheet (true);
        if (measureFileButton.onClick) measureFileButton.onClick();
    }
    // Leaving the tab hides an open sheet; coming back shows the same one.
    void placeResultSheet()
    {
        if (resultSheet == nullptr) return;
        const bool visible = resultSheetOpen && measurePanelVisible() && ! measureDisclosureBlocked
                          && resultSheetMode == displayedMeasureMode;
        resultSheet->setBounds (bodyArea.reduced (4));
        resultSheet->setVisible (visible);
        if (visible) resultSheet->toFront (false);
    }
    void placeResultsButton()
    {
        updateResultsRoom();
        resized();
        repaint (bodyArea);
    }
    void updateResultsRoom()
    {
        // Below this width the action row has no room for it; MEASURE widens the window itself.
        measurement.resultsRoom = resultsOffered() && getWidth() >= 560
            ? measure_face::signalButtonWidth (presentationContext(), "View results", 105) : 0;
        if (measurement.resultsRoom == 0) viewResultsButton.setVisible (false);
        if (viewResultsButton.getParentComponent() == nullptr)
        {
            addChildComponent (viewResultsButton);
            viewResultsButton.setComponentID ("measure-view-results");
            viewResultsButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);
            viewResultsButton.onClick = [this] { openResultSheet(); };
        }
    }
    // Beside Save result; where there is no Save result, in its place.
    void layoutResultsButton (juce::Rectangle<int> body, bool available)
    {
        const auto room = measurement.resultsRoom;
        juce::Rectangle<int> box;
        if (available && room > 0 && resultsOffered())
        {
            const auto row = body.reduced (8).removeFromTop (26);
            if (measureResponsePresented())
            {
                const auto layout = resultsSignalLayout (body);
                const auto slots = measure_face::signalDoneControls (body, layout, presentationContext(),
                                                                   measureAbPresented, changePlan.isVisible(), room);
                if (measureFileButton.isVisible() || slots.headerWidth != 0
                    || acceptsMeasureFilePresentation (measureFileToken))
                {
                    box = slots.headerWidth != 0 ? layout.header.withTrimmedLeft (layout.header.getWidth() - slots.headerWidth)
                                                 : row.withX (row.getX() + slots.saveX).withWidth (slots.saveWidth);
                    if (measureFileButton.isVisible())
                    {
                        measureFileButton.setBounds (box.withTrimmedRight (juce::jmin (room, box.getWidth() / 2)).reduced (1, 1));
                        box = box.withTrimmedLeft (measureFileButton.getRight() - box.getX());
                    }
                }
                else // Nothing to save: only its own room, before PLAN.
                    box = row.withX (measure_face::signalPlanAction (body, layout).getX());
                box = box.withWidth (juce::jmin (room, box.getWidth())).reduced (1, 1);
            }
            else if (displayedMeasureMode == 0)
            {
                const auto spare = row.getWidth() - measure_face::modeControlWidth (row.getWidth());
                box = measure_face::AutoActionStrip (row.withWidth (spare), measureFileButton.isVisible()
                                                     && ! compactAutoSave (body), room, measurement.autoRunExtra).view.reduced (1, 0);
            }
            else
                box = row.withX (measureFileButton.isVisible() ? measureFileButton.getRight() + 1 : row.getX())
                          .withWidth (juce::jmin (room, row.getWidth() - measure_face::modeControlWidth (row.getWidth()))).reduced (1, 0);
        }
        viewResultsButton.setBounds (box);
        viewResultsButton.setPresentationContext (presentationContext());
        viewResultsButton.setVisible (! box.isEmpty());
        markResultsFirst (! box.isEmpty());
        placeResultSheet();
    }
    // After a finished measurement "View results" is filled: the first action, Save result the next.
    void markResultsFirst (bool shown)
    {
        viewResultsButton.setLead (shown && (displayedMeasureMode == 0 ? ! measurement.active()
            : displayedMeasureMode == 1 ? (*results)[1].status.isNotEmpty() : ! measurement.signal.takeRequested));
    }
    measure_face::MeasureLayout resultsSignalLayout (juce::Rectangle<int> body) const
    {
        const auto& signal = measurement.signal;
        const measure_face::MeasureLayout layout (measureContent (body));
        return signal.selection.usable() && signal.viewingPlan && ! measureAbSelected()
            ? layout.compactSelectedSignalPlan() : layout;
    }
    using ResultRecords = std::array<measure_face::ResultRecord, 3>;
    std::shared_ptr<ResultRecords> results = std::make_shared<ResultRecords>();
    std::unique_ptr<measure_face::ResultSheet> resultSheet;
    Button viewResultsButton { "View results", true };
    std::uint8_t resultSheetMode {};
    std::uint64_t sheetSoundToken {}, sheetFile {}; // the reading the open list shows
    bool resultSheetOpen {};
public:
