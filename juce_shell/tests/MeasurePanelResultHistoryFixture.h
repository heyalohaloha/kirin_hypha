// Internal implementation fragment: included at the original scope.
#include "StoppedSignalMenuReasonFixture.h"
inline void verifyNextAutoBlockDoesNotReplaceCompletedResult()
{
    const i18n::ScopedLanguage english (i18n::Language::english);
    using namespace measure_face;
    const auto viewHeap = std::make_unique<observatory::View> (observatory::Role::post);
    auto& view = *viewHeap;
    view.setSize (900, 600); view.setVisible (true);
    view.setDomain (observatory::Domain::measure);
    view.restoreMeasureMode (0);
    AutoSnapshot saved;
    saved.run = 31; saved.revision = 7; saved.stage = SessionStage::complete;
    saved.measured = 1; saved.decided = 1;
    ObservedPoint point;
    point.selection.origin = {31, 1}; point.selection.plan = 8; point.selection.sampleRate = 48000;
    point.selection.buffer = 512; point.selection.repeats = 1; point.selection.family = "LATENCY";
    point.selection.segments = {{ Wave::sine, 1000., 1000., -18., 48000, 1, "L/R" }};
    point.measured = point.coherent = true;
    saved.points.push_back (point);
    // DELAY is the primary inventory slot. LATENCY is the detailed plan family,
    // not the inventory title; with LATENCY this fixture placed 123.0 on a later page.
    saved.rows.push_back ({"DELAY", "123.0 ms", "HISTORY", point.selection.origin, {}});
    auto foreign = saved.rows.front().origin;
    ++foreign.run;
    KIRIN_REQUIRE (saved.lookup (saved.rows.front().origin) != nullptr);
    KIRIN_REQUIRE (saved.lookup (foreign) == nullptr); // same ordinal is not the same measured run
    SignalSnapshot availability;
    view.readProductSnapshots = [&] (auto& a, auto& s) { a = saved; s = availability; return true; };
    view.onSignalRequest = [] (bool, std::uint64_t, std::uint64_t) {};
    int starts = 0;
    view.onMeasureRequest = [&] (const auto&) { ++starts; return true; };
    view.setAutoSnapshot (saved);
    auto* run = dynamic_cast<juce::Button*> (view.findChildWithID ("measure-auto-run"));
    KIRIN_REQUIRE (run != nullptr && run->isVisible());
    view.setSignalControls (9, true);
    KIRIN_REQUIRE (run->getButtonText() == juce::String::fromUTF8 (u8"Check −60 dBFS")); // initial offer, not an acknowledgment
    availability.status = "BLOCKED BUFFER";
    view.setSignalSnapshot (availability); // status-only change, control ready signal intentionally still true
    KIRIN_REQUIRE (! run->isEnabled() && run->getButtonText() == "AUTO MEASURE"
                   && run->getDescription().contains ("I/O buffer"));
    run->onClick();
    KIRIN_REQUIRE (starts == 0);
    // N452's independent stale-control test, using N453's active Logic guidance.
    view.setSignalControls (9, false, "BLOCKED AU LOGIC STOPPED CALLBACK");
    KIRIN_REQUIRE (! run->isEnabled() && run->getDescription().contains ("Empty instrument"));
    run->onClick();
    KIRIN_REQUIRE (starts == 0);
    for (const auto width : {300, 900})
    {
        view.setSize (width, width * 2 / 3);
        text_style::ShownTextLog log;
        KIRIN_REQUIRE (view.createComponentSnapshot (view.getLocalBounds()).isValid());
        const auto showing = log.texts().joinIntoString (" ");
        const bool nextShown = showing.contains ("Next run") || showing.contains ("Check empty instrument track"); // action alone when only it fits (v33z237)
        if (! nextShown || ! showing.contains ("123.0"))
            std::cerr << "retained AUTO run 31 + blocked next start at width " << width
                      << ": " << showing.toStdString() << '\n';
        KIRIN_REQUIRE (nextShown && showing.contains ("123.0"));
    }
    availability.status.clear();
    view.setSignalSnapshot (availability);
    KIRIN_REQUIRE (! run->isEnabled()); // Old text disappearing does not authorise a fresh start.
    view.setSignalControls (9, true);
    KIRIN_REQUIRE (run->getDescription().contains ("Wait") && run->getButtonText() == juce::String::fromUTF8 (u8"Check −60 dBFS"));
    KIRIN_REQUIRE (starts == 0);
}

inline void verifyFreshMeasurePromptInstructions()
{
    using Layout = measure_face::MeasureLayout;
    const auto say = [] (const char* text) { return juce::String::fromUTF8 (text); };
    const auto waiting = Layout::confirmationHelp (false, false);
    KIRIN_REQUIRE (waiting.contains ("Wait") && ! waiting.contains ("press"));
    KIRIN_REQUIRE (waiting == Layout::confirmationHelp (false, false, true));
    KIRIN_REQUIRE (Layout::confirmationHelp (false, true, true).contains (say (u8"確認しています")));
    const auto first = Layout::confirmationHelp (true, false);
    const auto asking = Layout::confirmationHelp (true, false, true);
    KIRIN_REQUIRE (first.contains ("master meter") && first.contains (say (u8"−60")) && first.contains ("DAW stopped"));
    KIRIN_REQUIRE (! first.containsIgnoreCase ("two") && ! first.containsIgnoreCase ("twice")); // the engine decides how many
    KIRIN_REQUIRE (asking.startsWith ("Did the master meter stay still?") && asking.contains ("press Stop"));
    for (const bool question : { false, true })
    {
        const auto ja = Layout::confirmationHelp (true, true, question);
        KIRIN_REQUIRE (ja.contains (say (u8"マスターのメーター")) && ! ja.contains (say (u8"ください")) && ! ja.contains (say (u8"回")));
    }
    KIRIN_REQUIRE (Layout::confirmationHelp (true, true, true).contains (say (u8"動きませんでしたか？")));
}

inline void verifyInterruptedAutoIsNotCompleteOrCrossRun()
{
    using namespace measure_face;
    AutoSnapshot a;
    a.run = 31; a.interruptedRun = 31; a.measured = 2; a.stage = SessionStage::stopped;
    KIRIN_REQUIRE (! a.hasInterruptedResults()); // A SIGNAL or stale chart is not an AUTO row.
    a.autoObservedRun = 31;
    KIRIN_REQUIRE (! a.knowsAutoInterruption (false, 0, false, 0));  // no observed control, absence only
    KIRIN_REQUIRE (! a.knowsAutoInterruption (false, 30, false, 31)); // not our revoke, no replacement
    KIRIN_REQUIRE (a.knowsAutoInterruption (false, 31, false, 0));    // exact prior generation
    KIRIN_REQUIRE (a.knowsAutoInterruption (false, 0, true, 0));      // directly observed route invalidation
    KIRIN_REQUIRE (a.knowsAutoInterruption (false, 0, false, 32));    // new observed stopped offer
    KIRIN_REQUIRE (a.knowsAutoInterruption (true, 0, false, 0));      // accepted explicit Stop
    KIRIN_REQUIRE (a.hasInterruptedResults() && a.fileToken == 0);
    a.run = 32;
    KIRIN_REQUIRE (! a.hasInterruptedResults());
    a.run = 31; a.measured = 0;
    KIRIN_REQUIRE (! a.hasInterruptedResults());
    a.measured = 2; a.stage = SessionStage::complete;
    KIRIN_REQUIRE (! a.hasInterruptedResults());
    a.stage = SessionStage::preparing;
    KIRIN_REQUIRE (! a.hasInterruptedResults());
    a = {};
    KIRIN_REQUIRE (! a.hasInterruptedResults());
    KIRIN_REQUIRE (! SignalSnapshot {}.takeInterrupted);
}

inline void verifySignalInterruptionStaysOnAcceptedTake()
{
    using namespace measure_face;
    for (const auto* phrase : { "PARTIAL NO STEREO FLOOR", "PARTIAL NEED MATCHED AXIS",
            "PARTIAL NO INDEPENDENT FLOOR", "PARTIAL NEED PINK", "PARTIAL NO RESOLVED TRANSITION",
            "PARTIAL NO STABLE BURST", "PARTIAL NO STABLE STEP", "PARTIAL NO QUIET REFERENCE",
            "PARTIAL UNSETTLED", "PARTIAL FINAL NEAR ZERO",
            "PINK LOW COHERENCE", "NO SINGLE DELAY" })
        KIRIN_REQUIRE (::hypha::measure_face::signalTerminalTranslationKey (phrase) == phrase);
    KIRIN_REQUIRE (::hypha::measure_face::signalTerminalTranslationKey ("PARTIAL UNSETTLED -52.43 ... -51.02 dBFS RMS") == "PARTIAL UNSETTLED");
    KIRIN_REQUIRE (::hypha::measure_face::signalTerminalTranslationKey (u8"PARTIAL NO STEREO FLOOR  < −144 dBFS") == "PARTIAL NO STEREO FLOOR");
    KIRIN_REQUIRE (::hypha::measure_face::signalTerminalTranslationKey ("PARTIAL UNSETTLEDNESS").empty());
    KIRIN_REQUIRE (::hypha::measure_face::signalTerminalTranslationKey ("POST MUTE").empty());
    for (const auto* reason : {"DELAY UNREAD RETRY", "DELAY UNSTABLE RETRY"})
    {
        KIRIN_REQUIRE (signalTerminalTranslationKey (reason) == reason);
        KIRIN_REQUIRE (! compactDelayTerminal (reason).empty());
        KIRIN_REQUIRE (signalTerminalEnglishText (reason).find ("measure again while stopped") != std::string_view::npos);
    }
    KIRIN_REQUIRE (compactDelayTerminal ("DELAY UNREAD RETRY") != compactDelayTerminal ("DELAY UNSTABLE RETRY"));
    KIRIN_REQUIRE (signalTerminalTranslationKey ("DELAY BY FREQUENCY  0.25 ... 1.50 samples") == "DELAY BY FREQUENCY");
    KIRIN_REQUIRE (::hypha::measure_face::signalTerminalEnglishText ("PARTIAL NEED PINK")
        == "Partial result: select pink noise to measure this");
    KIRIN_REQUIRE (::hypha::measure_face::signalTerminalEnglishText ("BLOCKED PAIR").empty());
    KIRIN_REQUIRE (::hypha::measure_face::signalTerminalTranslationKey ("BLOCKED PAIR").empty());
    SignalSnapshot s;
    s.selection.plan = 1;
    s.selection.sampleRate = 48000;
    s.selection.buffer = 512;
    s.selection.repeats = 3;
    s.selection.segments.push_back ({ Wave::sine, 1000., 0., -18., 48000, 1, "L/R" });
    KIRIN_REQUIRE (! s.fileResultVisible());
    s.standaloneReceipt = 77;
    signal_product::ResultSnapshot source;
    AutoSnapshot first, reopened;
    SignalSnapshot visible;
    source.signal = s;
    source.automatic.revision = 9;
    KIRIN_REQUIRE (source.copyForView (first, visible) && visible.standaloneReceipt == 77);
    KIRIN_REQUIRE (! source.copyForView (first, visible));
    visible = {};
    KIRIN_REQUIRE (source.copyForView (reopened, visible) && visible.standaloneReceipt == 77);
    source.signal.startTake (100, false);
    source.automatic.status = "BLOCKED PAIR";
    ++source.automatic.revision;
    KIRIN_REQUIRE (source.copyForView (reopened, visible) && ! visible.standaloneReceipt);
    KIRIN_REQUIRE (reopened.status == "BLOCKED PAIR" && ! source.copyForView (reopened, visible));
    AutoSnapshot fresh;
    KIRIN_REQUIRE (source.copyForView (fresh, visible) && fresh.status == "BLOCKED PAIR");
    KIRIN_REQUIRE (s.fileResultVisible());
    s.startTake (100, false);
    KIRIN_REQUIRE (! s.standaloneReceipt && ! s.fileResultVisible());
    KIRIN_REQUIRE (! s.observeTakeInterruption (0)); // absent lease
    KIRIN_REQUIRE (! s.observeTakeInterruption (99)); // old origin / other press
    s.startTake (101, true); // confirmed body after this pilot
    KIRIN_REQUIRE (s.acceptsStopGeneration (100) && s.acceptsStopGeneration (101));
    s.takeStopGeneration = 100; // user Stop accepted for preceding its own pilot action
    KIRIN_REQUIRE (s.observeTakeInterruption (0) && s.takeInterrupted && ! s.takeRequested);
    KIRIN_REQUIRE (! s.observeTakeInterruption (101));
    s.startTake (102, false);
    KIRIN_REQUIRE (! s.observeTakeInterruption (100) && ! s.takeInterrupted);
    KIRIN_REQUIRE (s.observeTakeInterruption (102));
    s.startTake (103, false);
    s.takeRequested = false; // receipt already settled, idle read is not interrupted
    KIRIN_REQUIRE (! s.observeTakeInterruption (103));
    s.startTake (0, false);
    KIRIN_REQUIRE (! s.takeInterrupted && ! s.acceptsStopGeneration (0));
}

inline void verifyBlockHasRecoveryText()
{
    using measure_face::MeasureLayout;
    const i18n::ScopedLanguage language (i18n::Language::japanese);
    for (const auto* code : { "BLOCKED PAIR",
             "BLOCKED PLAN",
             "BLOCKED REAPER FAMILY", "BLOCKED REAPER DEVICE BUFFER",
             "BLOCKED ADMISSION",
             "BLOCKED PENDING",
             "BLOCKED AU SEPARATE PROCESS",
             "BLOCKED AU FORMAT",
             "BLOCKED AU RECORDING OR BYPASS",
             "BLOCKED PLAYING" })
    {
        const auto english = MeasureLayout::blockText (code);
        const auto japanese = i18n::tr (english);
        KIRIN_REQUIRE (english.isNotEmpty() && japanese != english);
        // The reason is followed by a recovery step: a second English sentence, and in
        // Japanese either a sentence or a short label on its own line (N555, v28).
        KIRIN_REQUIRE (english.contains (". "));
        KIRIN_REQUIRE (japanese.contains (juce::String::fromUTF8 (u8"。"))
                       || juce::StringArray::fromLines (japanese).size() >= 2);
        KIRIN_REQUIRE (! english.startsWith ("BLOCKED ") && ! japanese.startsWith ("BLOCKED "));
    }
}

inline void verifyCurrentSaveHistoricalOpenAndCompareStaySeparate()
{
    using namespace measure_face;
    using auto_display::mayPresentHistoricalCopy;
    using auto_display::sameHistoricalCopyOffer;

    // Same normal AUTO scope, live/current result or not; the normal Save sheet always takes precedence.
    KIRIN_REQUIRE (! mayPresentHistoricalCopy (true, false, false, true));
    KIRIN_REQUIRE (mayPresentHistoricalCopy (true, false, true, true));
    KIRIN_REQUIRE (! mayPresentHistoricalCopy (true, true, true, true));
    KIRIN_REQUIRE (mayPresentHistoricalCopy (true, false, true, true)); // a new explicit choice after returning
    KIRIN_REQUIRE (! mayPresentHistoricalCopy (false, false, true, true));
    KIRIN_REQUIRE (sameHistoricalCopyOffer (27, 27) && ! sameHistoricalCopyOffer (27, 28)
        && ! sameHistoricalCopyOffer (0, 0));

    // The rendered current result, save marker and the two independent notice controls coexist.
    const auto viewHeap = std::make_unique<observatory::View> (observatory::Role::post);
    auto& view = *viewHeap;
    view.setSize (900, 600); view.setVisible (true);
    view.setDomain (observatory::Domain::measure);
    view.restoreMeasureMode (0);
    AutoSnapshot current;
    current.run = current.autoObservedRun = 31;
    current.revision = 8;
    current.measured = current.decided = 1;
    current.fileToken = 90;
    current.stage = SessionStage::complete;
    view.setAutoSnapshot (current);
    view.setMeasureFilePresentation (90);
    const auto before = view.measureFileModeGeneration();
    KIRIN_REQUIRE (view.acceptsMeasureFilePresentation (90) && view.currentAutoComparison()
        && view.currentAutoComparison()->run == 31 && view.currentAutoComparison()->fileToken == 90);
    juce::Component notices;
    hypha::measure_open::SavedResultNotice manual;
    hypha::measure_open::SavedResultNotice previous { true };
    notices.addChildComponent (manual);
    notices.addChildComponent (previous);
    KIRIN_REQUIRE (manual.findChildWithID ("measure-open-in-kirin-os")
        && ! manual.findChildWithID ("previous-auto-open-in-kirin-os")
        && previous.findChildWithID ("previous-auto-open-in-kirin-os")
        && ! previous.findChildWithID ("measure-open-in-kirin-os"));
    previous.clear(); // historical presentation invalidation, not a file action or save callback
    const auto displayedRevision = view.currentAutoComparison()->revision;
    KIRIN_REQUIRE (view.acceptsMeasureFilePresentation (90) && view.measureFileModeGeneration() == before
        && view.currentAutoComparison() && view.currentAutoComparison()->revision == displayedRevision);
    current.revision = 9;
    view.setAutoSnapshot (current);
    KIRIN_REQUIRE (view.currentAutoComparison() && view.currentAutoComparison()->revision != displayedRevision
        && sameHistoricalCopyOffer (27, 27));
    // A rolling SOUND value keeps the generation a saved notice is tied to; losing the offer does not.
    view.restoreMeasureMode (1);
    view.setMeasureFilePresentation (91);
    const auto sound = view.measureFileModeGeneration();
    view.setMeasureFilePresentation (92);
    KIRIN_REQUIRE (view.acceptsMeasureFilePresentation (92) && view.measureFileModeGeneration() == sound);
    view.setMeasureFilePresentation (0);
    KIRIN_REQUIRE (view.measureFileModeGeneration() != sound);
}

inline void verifyMeasurePanel()
{
    verifyCurrentSaveHistoricalOpenAndCompareStaySeparate();
    verifyBlockHasRecoveryText();
    verifySignalInterruptionStaysOnAcceptedTake();
    verifyNextAutoBlockDoesNotReplaceCompletedResult();
    verifyInterruptedAutoIsNotCompleteOrCrossRun();
    verifyPassiveSignalPlanReason();
    verifyStoppedSignalMenuReason();
    verifyFreshMeasurePromptInstructions();
    verifyAppRematchRailAndIndependentShortfalls();
    verifyLogicAutoSignalBlockCopy();
    verifyMeasureSaveSheetOneClickInSandbox();
    verifySaveWords();
    using ::require;
    verifyAutoCardSources();
    verifyAutoUnreadItem();
    verifyAutoRewind();
    verifyAutoLevelReasons();
    verifyAutoInventorySizes();
    response_hero_cases::verify(); response_hero_cases::verifyFit();
    if (juce::SystemStats::getEnvironmentVariable ("KIRIN_MEASURE_PANELS", {}).isNotEmpty())
    {
        auto preview = std::make_unique<observatory::View> (observatory::Role::post);
        preview->setVisible (true);
        preview->setDomain (observatory::Domain::measure);
        renderMeasurePanels (*preview);
    }
    verifyMeasureLocalWriter();
    i18n::ScopedLanguage language (i18n::Language::japanese);
    auto editor = std::make_unique<observatory::View> (observatory::Role::post);
    auto& view = *editor;
    view.setSize (600, 400);
    view.setVisible (true);
    view.addToDesktop (juce::ComponentPeer::windowIsTemporary); // JUCE gives a handler only to a component with a window
    view.setDomain (observatory::Domain::measure);
    const auto find = [&] (const char* id) {
        auto* button = dynamic_cast<juce::Button*> (view.findChildWithID (id));
        KIRIN_REQUIRE (button != nullptr);
        return button;
    };
    const auto read = [&] {
        text_style::ShownTextLog log;
        KIRIN_REQUIRE (view.createComponentSnapshot (view.getLocalBounds()).isValid());
        return log.texts().joinIntoString ("");
    };
    auto* start = find ("measure-signal-start");
    auto* stop = find ("measure-signal-stop");
    KIRIN_REQUIRE (view.autoPresented() && ! view.measureLiveSelected());
    view.setMeasureSound ({}, {}, "POST -16.0 LUFS-M");
    KIRIN_REQUIRE (! read().contains ("POST -16.0"));
    view.restoreMeasureMode (1); // The following existing assertions describe SOUND, not AUTO.
    KIRIN_REQUIRE (view.measureLiveSelected() && ! start->isVisible() && ! stop->isVisible());
    view.setMeasureSound ({}, "POST can measure alone. To compare, choose PRE above; if none is listed, add PRE before POST.", "POST -16.0 LUFS-M");
    const auto solo = read();
    KIRIN_REQUIRE (solo.contains ("POST -16.0") && solo.contains (juce::String::fromUTF8 (u8"上でPRE")));
    view.restoreMeasureMode (1);
    KirinMeasureSoundView sound {};
    sound.count = 1;
    sound.points[0] = { 0., -20., -16., 4. };
    view.setMeasureSound (sound, {}, "PRE -20.0   POST -16.0 LUFS-M");
    view.setMeasureFilePresentation (10);
    auto* save = find ("measure-save-result");
    auto* autoMode = find ("measure-auto");
    auto* signalMode = find ("measure-signal");
    auto* soundMode = find ("measure-sound");
    KIRIN_REQUIRE (autoMode->getDescription().startsWith (i18n::tr ("AUTO runs a series of tests and gathers the results.")));
    KIRIN_REQUIRE (signalMode->getDescription().startsWith (i18n::tr ("SIGNAL measures the selected test.")));
    KIRIN_REQUIRE (soundMode->getDescription().startsWith (i18n::tr ("SOUND compares the same 400 ms of playback. No test tone.")));
    KIRIN_REQUIRE (autoMode->getDescription().endsWith (i18n::tr ("Wait for Start to be enabled, then press it once.")));
    KIRIN_REQUIRE (signalMode->getDescription().endsWith (i18n::tr ("Choose a test. Press Start when it is enabled.")));
    KIRIN_REQUIRE (soundMode->getDescription().endsWith (i18n::tr ("Play a passage through PRE and POST in the DAW.")));
    KIRIN_REQUIRE (autoMode->getDescription().contains ("PRE") && signalMode->getDescription().contains ("POST"));
    view.setSize (900, 600);
    sound.points[0] = { 0., -20., -20., 0. };
    view.setMeasureSound (sound, {}, "PRE -20.0   POST -20.0 LUFS-M");
    KIRIN_REQUIRE (read().contains ("0 LU")); // axis reference from a valid paired 0, not a missing value
    sound.points[0] = { 0., -20., -24., -4. };
    view.setMeasureSound (sound, {}, "PRE -20.0   POST -24.0 LUFS-M");
    KIRIN_REQUIRE (read().contains ("0 LU")); // not a positive or negative threshold
    view.setMeasureSound ({}, "Waiting for the same 400 ms through PRE and POST.", {});
    KIRIN_REQUIRE (! read().contains ("0 LU"));
    KirinMeterSession meter {};
    meter.generation = 2;
    meter.measurement_epoch = 4;
    KirinMeasureSoundView accepted {};
    accepted.count = 1;
    accepted.points[0] = { 0., -20., -16., 4. };
    view.rememberSoundResult (10, "PRE -20.0   POST -16.0 LUFS-M", "12:34:56", meter, accepted);
    // The time rides with a shown reading (painter: soundView.count != 0), not with the waiting state above.
    sound.points[0] = { 0., -20., -16., 4. };
    view.setMeasureSound (sound, {}, "PRE -20.0   POST -16.0 LUFS-M");
    KIRIN_REQUIRE (read().contains ("12:34:56"));
    for (const int width : { 300, 375, 450, 600, 750, 900 })
    {
        view.setSize (width, width * 2 / 3);
        KIRIN_REQUIRE (save->isVisible() && ! save->getBounds().intersects (find ("measure-auto")->getBounds()));
    }
    KIRIN_REQUIRE (! view.showFinishedSound (11, meter));
    KIRIN_REQUIRE (view.showFinishedSound (10, meter));
    KIRIN_REQUIRE (read().contains (juce::String::fromUTF8 (u8"測定完了 12:34:56")));
    // A comparison whose host report is missing is not evidence against an already accepted SOUND take.
    auto comparison = observatory::LiveCompareFooter {};
    comparison.active = comparison.matched = true;
    comparison.matchEvidence = hypha::live_compare_ui::NamedComparisonEvidence::transportUnknown;
    view.setLiveCompareFooter (comparison);
    const auto soundDuringUnknown = read();
    KIRIN_REQUIRE (soundDuringUnknown.contains (juce::String::fromUTF8 (u8"測定完了 12:34:56"))
        && soundDuringUnknown.contains (juce::String::fromUTF8 (u8"−16.0 LUFS")) /* the large SOUND figure names POST in its own card */ && save->isVisible()
        && view.acceptsMeasureFilePresentation (10));
    view.setLiveCompareFooter ({});
    ++meter.generation;
    KIRIN_REQUIRE (! view.showFinishedSound (10, meter));
    --meter.generation;
    view.resumeSound();
    KIRIN_REQUIRE (! view.showFinishedSound (10, meter));
    // Ordinary tab changes are neither a new trial nor a save.
    view.rememberSoundResult (12, "PRE -19.0   POST -16.0 LUFS-M", "12:35:01", meter);
    KIRIN_REQUIRE (view.showFinishedSound (12, meter));
    view.restoreMeasureMode (2);
    KIRIN_REQUIRE (! save->isVisible() && ! view.acceptsMeasureFilePresentation (12));
    view.restoreMeasureMode (0);
    KIRIN_REQUIRE (! view.acceptsMeasureFilePresentation (12));
    view.restoreMeasureMode (1);
    KIRIN_REQUIRE (! view.showFinishedSound (10, meter) && view.showFinishedSound (12, meter));
    KIRIN_REQUIRE (read().contains (juce::String::fromUTF8 (u8"測定完了 12:35:01")));
    view.markFinishedSoundSaved (10); // a prior save cannot consume a later result
    view.restoreMeasureMode (2);
    view.restoreMeasureMode (1);
    KIRIN_REQUIRE (view.showFinishedSound (12, meter));
    view.markFinishedSoundSaved (12);
    KIRIN_REQUIRE (view.showFinishedSound (12, meter)); // still visible until leaving the page
    view.restoreMeasureMode (2);
    view.restoreMeasureMode (1);
    KIRIN_REQUIRE (! view.showFinishedSound (12, meter)); // saved result is not an unsaved take
    view.rememberSoundResult (13, "PRE -18.0   POST -16.0 LUFS-M", "12:35:02", meter);
    KIRIN_REQUIRE (view.showFinishedSound (13, meter)); // a new completed take replaces the old one
    view.setMeasureDisclosureBlocked (true);
    view.setMeasureDisclosureBlocked (false);
    KIRIN_REQUIRE (! view.showFinishedSound (13, meter));
    view.restoreMeasureMode (2);
    KIRIN_REQUIRE (! save->isVisible() && ! view.acceptsMeasureFilePresentation (10));
    measure_face::SignalSnapshot bounded; // a floor bound follows the reason; the reason is still translated
    bounded.status = juce::String::fromUTF8 (u8"PARTIAL NEED PINK  < −144 dBFS");
    view.setSignalSnapshot (bounded);
    const auto boundedText = read();
    KIRIN_REQUIRE (boundedText.contains (juce::String::fromUTF8 (u8"一部欠測：ピンク選択")) && ! boundedText.contains ("PARTIAL"));
    view.setSignalSnapshot ({});
    auto* planPicker = find ("measure-plan");
    for (const int width : { 300, 375, 450, 900 })
    {
        view.setSize (width, width * 2 / 3);
        // JUCE's getWantsKeyboardFocus() is false while a control is disabled, and this PLAN is disabled
        // (checked below) when no plan is offered; so check the keyboard order the product gave it.
        KIRIN_REQUIRE (planPicker && planPicker->isVisible() && planPicker->getExplicitFocusOrder() == 41);
        KIRIN_REQUIRE (! planPicker->getBounds().intersects (signalMode->getBounds()));
        KIRIN_REQUIRE (planPicker->getAccessibilityHandler() != nullptr
            && planPicker->getAccessibilityHandler()->getRole() == juce::AccessibilityRole::button);
        KIRIN_REQUIRE (planPicker->getAccessibilityHandler()->getTitle() == i18n::tr ("Choose a SIGNAL plan"));
        KIRIN_REQUIRE (! planPicker->isEnabled()); // no synthetic plan or measurement when no authorized offer exists
    }
    KIRIN_REQUIRE (! start->isEnabled() && ! stop->isEnabled());
    unsigned actions = 0;
    view.onSignalRequest = [&] (bool begin, auto generation, auto revision) {
        KIRIN_REQUIRE (generation == 7 && revision == view.measureFileModeGeneration());
        actions |= begin ? 1u : 2u;
    };
    start->onClick();
    KIRIN_REQUIRE (actions == 0);
    view.setSignalControls (7, true);
    start->onClick();
    view.setSignalControls (7, false);
    stop->onClick();
    KIRIN_REQUIRE (actions == 3 && ! start->isEnabled() && stop->isEnabled());
    auto abHeap = std::make_unique<KirinMeasureAbView>();
    auto& ab = *abHeap;
    ab.current_count = 1;
    view.setMeasureAb (9, ab, KIRIN_MEASURE_AB_READY);
    auto* compare = find ("measure-response-ab");
    KIRIN_REQUIRE (compare->getTitle() == i18n::tr ("Compare measured curves, not audio"));
    KIRIN_REQUIRE (find ("measure-response-pin-a")->getTitle() == i18n::tr ("Pin the measured curve as A"));
    unsigned displayedComparisons = 0;
    view.onMeasureAbViewChanged = [&] { ++displayedComparisons; };
    view.setSize (900, 600);
    KIRIN_REQUIRE (compare->isVisible());
    compare->setToggleState (true, juce::dontSendNotification);
    compare->onClick();
    KIRIN_REQUIRE (compare->getToggleState() && displayedComparisons == 1);
    compare->setToggleState (false, juce::dontSendNotification);
    compare->onClick();
    KIRIN_REQUIRE (displayedComparisons == 2);
    view.setMeasureFilePresentation (12);
    for (const int width : { 300, 375, 450, 600, 750, 900 })
    {
        view.setSize (width, width * 2 / 3);
        KIRIN_REQUIRE (start->isVisible() && stop->isVisible());
        KIRIN_REQUIRE (! start->getBounds().intersects (stop->getBounds()));
        for (auto* other : { save, find ("measure-response-pin-a"), find ("measure-response-pin-b"),
                             find ("measure-response-ab"), find ("measure-auto") })
            if (other->isVisible())
            {
                KIRIN_REQUIRE (! start->getBounds().intersects (other->getBounds()));
                KIRIN_REQUIRE (! stop->getBounds().intersects (other->getBounds()));
            }
    }
    view.setMeasureDisclosureBlocked (true);
    KIRIN_REQUIRE (! start->isVisible() && ! stop->isVisible() && ! save->isVisible());
    view.setMeasureDisclosureBlocked (false);
    view.setDomain (observatory::Domain::level);
    KIRIN_REQUIRE (! start->isVisible() && ! stop->isVisible());
}
