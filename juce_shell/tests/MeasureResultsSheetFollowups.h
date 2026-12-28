// The follow-ups of 12-27 (stopped SIGNAL, header row, signs, dots). Included by MeasureResultsSheetContract.h.
namespace followup
{
inline bool japaneseNow() { return i18n::current() == i18n::Language::japanese; }
// A stopped SIGNAL take: the footer says part-way, and right under the title stand why, whether
// the results so far can be saved and what comes next.
inline bool stoppedSignal (observatory::View& view)
{
    using namespace measure_face;
    const auto footer = japaneseNow() ? juce::String::fromUTF8 (u8"途中結果") : juce::String ("Partial result");
    bool ok = true;
    if (view.footerStatusForTest() != footer) ok = fail ("stopped SIGNAL footer says " + view.footerStatusForTest());
    view.openResultSheet();
    auto* sheet = dynamic_cast<ResultSheet*> (view.findChildWithID ("measure-results-sheet"));
    const auto& lines = sheet->data().lines;
    const auto why = autoEndReason (autoEndKind (signal_product::wait_cause::Cause::callbackGap), japaneseNow(), 0);
    if (lines.size() < 2 || lines[0].kind != ResultSheetData::Kind::note || lines[0].cells[0] != why
        || ! lines[1].cells[0].contains (i18n::tr ("Results so far can be saved.")))
        ok = fail ("stopped SIGNAL does not say why and what next");
    view.closeResultSheet();
    // Over the result figure the next press is PLAN; on the plan page it is the plan's own button,
    // named only while it can be pressed.
    auto* plan = dynamic_cast<juce::Button*> (view.findChildWithID ("measure-series"));
    if (plan == nullptr || ! plan->isVisible()) return fail ("no PLAN over the stopped SIGNAL result");
    const auto quoted = [] (const juce::String& name) {
        return japaneseNow() ? juce::String::fromUTF8 (u8"「") + name + juce::String::fromUTF8 (u8"」") : "\"" + name + "\""; };
    view.openResultSheet();
    sheet = dynamic_cast<ResultSheet*> (view.findChildWithID ("measure-results-sheet"));
    if (! sheet->data().lines[1].cells[0].contains (quoted (i18n::tr (plan->getButtonText()))))
        ok = fail ("the result figure's next step does not name PLAN: " + sheet->data().lines[1].cells[0]);
    view.closeResultSheet();
    plan->onClick();
    auto* start = dynamic_cast<juce::Button*> (view.findChildWithID ("measure-repeat"));
    if (start == nullptr || ! start->isVisible()) return fail ("no plan button on the plan page");
    for (const bool ready : { false, true })
    {
        start->setEnabled (ready); // as it stands at the press; a test cannot wait for a real offer
        view.openResultSheet();
        sheet = dynamic_cast<ResultSheet*> (view.findChildWithID ("measure-results-sheet"));
        const auto next = sheet->data().lines[1].cells[0];
        const auto name = i18n::tr (start->getButtonText());
        const bool pressed = next.contains (japaneseNow()
            ? juce::String::fromUTF8 (u8"「") + name + juce::String::fromUTF8 (u8"」を押します") : "ress \"" + name + "\"");
        if (next.contains (juce::String::fromUTF8 (MeasureLayout::signalPlanNextStep (true, japaneseNow())))
            || pressed != ready)
            ok = fail (juce::String ("stopped SIGNAL next step (ready ") + (ready ? "yes" : "no") + "): " + next);
        view.closeResultSheet();
    }
    return ok;
}
// Sonar, 12-27: the list's words are the screen's own, unknown names have no row, and a
// partial list says how many are missing in both languages.
inline bool listWords()
{
    using measure_face::SessionStage;
    at = "Sonar list words";
    const auto view = face (0);
    auto run = real_run_1223::view();
    run.run = run.autoObservedRun = 5; run.fileToken = 9;
    run.stage = SessionStage::complete; run.status = "PARTIAL 3"; run.pair.clear();
    const auto floor = juce::String::fromUTF8 (u8"< \u2212144 dBFS");
    if (! run.rows.empty()) run.rows.front().state = "UNCALIBRATED " + floor;
    view->readResultContext = [] (std::uint64_t) { return juce::StringArray { "", "", "", "", "", "", "", "", "", "" }; };
    view->setAutoSnapshot (run);
    view->setMeasureFilePresentation (9);
    const auto* sheet = audit::press (*view);
    if (sheet == nullptr) return fail ("not offered");
    const auto all = audit::words (*sheet);
    bool ok = true;
    if (all.contains ("POST | ---") || all.contains ("PRE | ---")) ok = fail ("a row that only says ---");
    if (! all.contains (i18n::tr ("Partial, items missing {count}").replace ("{count}", "3")))
        ok = fail ("no count of what is missing: " + all);
    if (japaneseNow() && all.contains ("UNCALIBRATED")) ok = fail ("an internal English word on the Japanese list");
    return ok;
}
// Everything the panel paints with these series.
inline juce::StringArray painted (const measure_face::SignalSnapshot& s)
{
    const auto view = audit::shownSignal (s);
    const hypha::text_style::ShownTextLog log;
    view->createComponentSnapshot (view->getLocalBounds());
    juce::StringArray texts;
    for (const auto& words : log.texts()) texts.add (words);
    return texts;
}
inline measure_face::SignalSnapshot curve (measure_face::Metric metric, const char* unit, const char* reference,
                                           const measure_face::SampleBin& bin, const char* family = "LEVEL x FREQ")
{
    auto s = audit::alone (family, "COMPLETE");
    s.standaloneReceipt = 0;
    s.viewingPlan = false; // the result figure, not the plan page
    measure_face::ResultSeries series;
    series.origin = s.selection.origin; series.plan = s.selection.plan;
    series.revision = series.trial = 1; series.qualified = true;
    series.metric = metric; series.unit = unit; series.reference = reference; series.band = family;
    series.bins.push_back (bin);
    s.results.push_back (series);
    return s;
}
// Save result in the list: the panel's own request; gone when there is no file to save.
inline bool saveFromList()
{
    at = "save from the list";
    const auto view = face (1);
    std::uint64_t asked = 0;
    view->onMeasureSaveFile = [&asked] (std::uint64_t token) { asked = token; };
    KirinMeterSession meter {}; meter.measurement_epoch = 5; meter.generation = 9;
    const auto values = sound_hero_cases::song (4., 0., false);
    view->setMeasureFilePresentation (73);
    view->setMeasureSound (values, {}, sound_hero_cases::summary (values));
    view->rememberSoundResult (73, sound_hero_cases::summary (values), "09:40:00", meter, values);
    view->showFinishedSound (73, meter);
    view->openResultSheet();
    auto* sheet = dynamic_cast<measure_face::ResultSheet*> (view->findChildWithID ("measure-results-sheet"));
    if (sheet == nullptr) return fail ("not opened");
    auto* save = dynamic_cast<juce::Button*> (sheet->findChildWithID ("measure-results-save"));
    if (save == nullptr || ! save->isVisible()) return fail ("no Save result in the list");
    save->onClick();
    if (asked != 73) return fail ("Save result in the list does not ask for the file");
    view->closeResultSheet();
    view->setMeasureFilePresentation (0);
    view->openResultSheet();
    if (save->isVisible()) return fail ("offers to save without a file");
    return true;
}
// The user's own Stop is said, and the next step starts with Close: the panel is behind the list.
inline bool stoppedByUser()
{
    using namespace measure_face;
    at = "stopped by the user";
    const auto view = face (0);
    auto run = real_run_1223::view();
    run.run = run.autoObservedRun = run.interruptedRun = 5;
    run.stage = SessionStage::stopped; run.status = "STOP"; run.ended = true; run.fileToken = 9;
    run.endCause = std::uint8_t (signal_product::wait_cause::Cause::userStop);
    view->setAutoSnapshot (run);
    view->setMeasureFilePresentation (9);
    const auto* sheet = audit::press (*view);
    if (sheet == nullptr || sheet->lines.size() < 2) return fail ("not offered");
    const auto why = sheet->lines[0].cells[0], next = sheet->lines[1].cells[0];
    const auto close = japaneseNow() ? juce::String::fromUTF8 (u8"「") + i18n::tr ("Close") + juce::String::fromUTF8 (u8"」を押して戻ります。")
                                     : "Press \"" + i18n::tr ("Close") + "\" to go back.";
    bool ok = true;
    if (why == i18n::tr ("Stopped part-way") || why.isEmpty()) ok = fail ("no reason for the user's Stop: " + why);
    if (! next.contains (close)) ok = fail ("the next step does not start with Close: " + next);
    return ok;
}
// sky40 5. The receipt's numbers are kept apart from the guidance that replaces the status.
inline bool numbersBeforeGuidance()
{
    at = "sky40 5";
    const auto guided = [] (const char* family, const char* words) {
        auto s = audit::alone (family, "TAIL ACTIVE");
        s.receiptWords = words;
        return s; };
    bool ok = true;
    auto view = audit::shownSignal (guided ("LEVEL x FREQ", "+0.50 dB / THD 0.010% / 20.0 kHz"));
    auto* sheet = audit::press (*view);
    if (sheet == nullptr || ! audit::words (*sheet).contains ("+0.50 dB") || ! audit::words (*sheet).contains ("0.010%"))
        ok = fail ("the value is lost behind the guidance");
    view = audit::shownSignal (guided ("DELAY", "12 samples"));
    sheet = audit::press (*view);
    if (sheet == nullptr || ! audit::words (*sheet).contains ("12 samples"))
        ok = fail ("an answer in words is lost behind the guidance");
    view = audit::shownSignal (guided ("LEVEL x FREQ", ""));
    if (audit::press (*view) != nullptr) ok = fail ("guidance counted as a measured value");
    return ok;
}
// sky40 4. A partial result is partial in the list and in the footer alike.
inline bool partialEverywhere()
{
    at = "sky40 4";
    auto s = audit::alone ("LEVEL", "+1.00 LU");
    s.loudness = std::array<double, 2> { -20., -19. };
    const auto view = face (2);
    auto run = real_run_1223::view();
    run.run = s.selection.origin.run;
    view->setAutoSnapshot (run);
    view->setSignalSnapshot (s);
    view->setMeasureStatusCaption (i18n::tr ("Partial result") + "  09:40:00");
    view->setMeasureFilePresentation (31);
    view->refreshResultRecord();
    const auto partial = japaneseNow() ? juce::String::fromUTF8 (u8"途中結果") : juce::String ("Partial result");
    const auto footer = view->footerStatusForTest();
    const auto* sheet = audit::press (*view);
    if (sheet == nullptr) return fail ("not offered");
    const auto all = audit::words (*sheet);
    bool ok = true;
    if (footer != partial) ok = fail ("the footer says " + footer);
    if (! all.contains (i18n::tr ("Partial result")) || all.contains (i18n::tr ("MEASUREMENT COMPLETE")))
        ok = fail ("the list says otherwise: " + all);
    return ok;
}
// sky40 6. "Continue from here" only while continuing is what the next press does.
inline bool resumeChosen()
{
    using measure_face::SessionStage;
    at = "sky40 6";
    bool ok = true;
    for (const bool continuing : { true, false })
    {
        const auto view = face (0);
        auto run = real_run_1223::view();
        run.run = run.autoObservedRun = run.interruptedRun = 5;
        run.stage = SessionStage::stopped; run.status = "STOP"; run.ended = true; run.fileToken = 9;
        run.resumable = true; run.continuing = continuing;
        run.endCause = std::uint8_t (signal_product::wait_cause::Cause::userStop);
        view->setAutoSnapshot (run);
        view->setMeasureFilePresentation (9);
        const auto* sheet = audit::press (*view);
        if (sheet == nullptr || sheet->lines.size() < 2) return fail ("not offered");
        const auto next = sheet->lines[1].cells[0];
        const bool says = next.contains (japaneseNow() ? juce::String::fromUTF8 (u8"続きから") : juce::String ("continue from here"));
        if (says != continuing) ok = fail ((continuing ? "does not offer to continue: " : "offers to continue while starting over: ") + next);
    }
    return ok;
}
// A finished list with one item missing names that, whatever cause was noted as its last lease closed.
inline bool finishedWithGaps()
{
    using namespace measure_face;
    at = "finished with gaps";
    bool ok = true;
    for (const auto cause : { signal_product::wait_cause::Cause::none, signal_product::wait_cause::Cause::requestChanged })
        for (const bool finished : { true, false })
        {
            ResultRecord record;
            record.automatic = real_run_1223::view();
            record.automatic.stage = finished ? SessionStage::complete : SessionStage::stopped;
            record.automatic.status = finished ? "PARTIAL 1" : "STOP";
            record.automatic.endCause = std::uint8_t (cause);
            const auto first = autoResultSheet (record).lines.front().cells[0];
            const bool gaps = first.contains (japaneseNow() ? juce::String::fromUTF8 (u8"一部の項目") : juce::String ("Some items"));
            if (gaps != finished) ok = fail ((finished ? "finished: " : "stopped: ") + first);
        }
    return ok;
}
// sky40 7. The difference column names its own unit.
inline bool differenceUnits()
{
    using namespace measure_face;
    at = "sky40 7";
    bool ok = true;
    for (const auto& [metric, unit, change] : { std::tuple<Metric, const char*, const char*> { Metric::loudness, "LUFS", "LU" },
                                                { Metric::loudness, "dBTP", "dB" }, { Metric::staticDb, "dBFS", "dB" } })
    {
        SampleBin bin; bin.x = 100.; bin.pre = -20.; bin.post = -19.; bin.delta = 1.; bin.coherent = true;
        ResultRecord record;
        record.signal = curve (metric, unit, "INTEGRATED", bin);
        const auto name = juce::String::fromUTF8 (u8"POST − PRE ") + change;
        bool found = false;
        for (const auto& line : signalResultSheet (record).lines)
            found = found || (line.kind == ResultSheetData::Kind::columns && line.cells.contains (name));
        if (! found) ok = fail (juce::String (unit) + " difference column lacks " + change);
    }
    return ok;
}
// The figure's cards and axes sign a difference as the list does; a transfer has its one card.
inline bool figureDifferences()
{
    using measure_face::Metric;
    at = "figure differences";
    bool ok = true;
    measure_face::SampleBin ratio; ratio.x = 1000.; ratio.post = 1.5; ratio.coherent = true;
    auto texts = painted (curve (Metric::responseDb, "dB", "POST / PRE", ratio));
    if (! texts.contains ("POST / PRE") || ! texts.contains ("+1.500 dB")
        || texts.contains (juce::String::fromUTF8 (u8"Δ POST − PRE")))
        ok = fail ("transfer card: " + texts.joinIntoString (" / "));
    measure_face::SampleBin both; both.x = -20.; both.pre = -20.; both.post = -18.; both.delta = 2.; both.coherent = true;
    texts = painted (curve (Metric::staticDb, "dBFS", "POST / PRE", both));
    if (! texts.contains ("+2.000 dB") || ! texts.contains ("-18.000 dBFS") && ! texts.contains (juce::String::fromUTF8 (u8"−18.000 dBFS")))
        ok = fail ("paired card: " + texts.joinIntoString (" / "));
    int signedTicks = 0;
    for (const auto& words : texts) signedTicks += words.startsWithChar ('+') && ! words.containsChar (' ') ? 1 : 0;
    if (signedTicks < 3) ok = fail ("the difference axis is unsigned");
    measure_face::SampleBin still = both; still.post = -20.; still.delta = 0.;
    texts = painted (curve (Metric::staticDb, "dBFS", "POST / PRE", still));
    if (! texts.contains ("0.000 dB")) ok = fail ("zero difference: " + texts.joinIntoString (" / "));
    measure_face::SampleBin loud = both; loud.x = 100.; loud.delta = 1.;
    texts = painted (curve (Metric::loudness, "LUFS", "INTEGRATED", loud));
    if (! texts.contains ("+1.00 LU")) ok = fail ("loudness column: " + texts.joinIntoString (" / "));
    measure_face::SampleBin turned = both; turned.x = 1000.; turned.delta = 0.5;
    auto pair = curve (Metric::phaseRad, "rad", "POST / PRE", turned);
    auto other = pair.results.front();
    other.trial = 2;
    pair.results.push_back (other);
    pair.selection.locked = true;
    pair.phaseComparison = pair.selection;
    texts = painted (pair);
    if (! texts.contains (juce::String::fromUTF8 (u8"+28.65 °"))) ok = fail ("A/B card: " + texts.joinIntoString (" / "));
    return ok;
}
// The line above the 600-wide SOUND figure is the editor's.
inline bool soundLine()
{
    at = "SOUND line";
    using measure_face::sound_hero::pairSummary;
    const auto delta = juce::String::fromUTF8 (u8"Δ ");
    return (pairSummary (-19.2, -15.2, 4.0).contains (delta + "+4.0 LU")
            && pairSummary (-15.2, -19.2, -4.0).contains (delta + juce::String::fromUTF8 (u8"−4.0 LU"))
            && pairSummary (-19.2, -19.2, 0.01).contains (delta + "0.0 LU"))
        || fail ("unsigned difference above the SOUND figure");
}
// The stop's cause can arrive one poll after the stop itself; without a file, saving is not offered.
inline bool lateCause()
{
    at = "late cause";
    auto s = audit::alone ("LEVEL", "+1.00 LU");
    s.loudness = std::array<double, 2> { -20., -19. };
    s.takeInterrupted = true;
    const auto view = audit::shownSignal (s);
    s.endCause = std::uint8_t (signal_product::wait_cause::Cause::callbackGap);
    view->setSignalSnapshot (s);
    view->refreshResultRecord();
    view->setMeasureFilePresentation (0);
    const auto* sheet = audit::press (*view);
    if (sheet == nullptr) return fail ("not offered");
    const auto all = audit::words (*sheet);
    if (! all.contains (autoEndReason (measure_face::autoEndKind (signal_product::wait_cause::Cause::callbackGap), false, 0)))
        return fail ("cause that came later is missing");
    if (! all.contains ("Save not available.")) return fail ("saving offered without a file");
    return true;
}
// Differences carry the sign the screen writes: +, the minus sign, and none for zero.
inline bool signs()
{
    at = "signs";
    bool ok = true;
    for (const auto& [shift, expected] : { std::pair<double, const char*> { 4., "+4.0" },
                                           std::pair<double, const char*> { -4., u8"\u22124.0" },
                                           std::pair<double, const char*> { 0., "0.0" } })
    {
        measure_face::ResultRecord record;
        record.sound = sound_hero_cases::song (shift, 0., false);
        bool found = false;
        for (const auto& line : measure_face::soundResultSheet (record).lines)
            if (line.kind == measure_face::ResultSheetData::Kind::row)
                found = found || line.cells[3] == juce::String::fromUTF8 (expected);
        if (! found) ok = fail (juce::String ("SOUND difference is not written ") + juce::String::fromUTF8 (expected));
    }
    measure_face::ResultRecord record;
    record.signal = audit::alone ("LEVEL x FREQ", "+1.50 dB / THD -90.00 dB / 20.0 kHz");
    if (! audit::words (measure_face::signalResultSheet (record)).contains ("+1.50 dB")) ok = fail ("SIGNAL difference unsigned");
    return ok;
}
// A row of one-line cells is one line high.
inline bool headerRow()
{
    at = "header row";
    const auto view = face (1);
    KirinMeterSession meter {}; meter.measurement_epoch = 5; meter.generation = 9;
    const auto values = sound_hero_cases::song (4., 0., false);
    view->setMeasureFilePresentation (73);
    view->setMeasureSound (values, {}, sound_hero_cases::summary (values));
    view->rememberSoundResult (73, sound_hero_cases::summary (values), "09:40:00", meter, values);
    view->showFinishedSound (73, meter);
    view->openResultSheet();
    auto* sheet = dynamic_cast<measure_face::ResultSheet*> (view->findChildWithID ("measure-results-sheet"));
    if (sheet == nullptr) return fail ("not opened");
    const auto heights = sheet->rowHeights();
    int one = 0, header = 0;
    for (std::size_t i = 0; i < sheet->data().lines.size() && i < heights.size(); ++i)
    {
        const auto& line = sheet->data().lines[i];
        if (line.kind == measure_face::ResultSheetData::Kind::pair && one == 0) one = heights[i];
        if (line.kind == measure_face::ResultSheetData::Kind::columns) header = heights[i];
    }
    if (header == 0 || header != one) return fail ("header row " + juce::String (header) + " for one line of " + juce::String (one));
    return true;
}
// A flat response: every isolated point stands clear of the zero line it lies on.
inline bool flatDotsSeen (observatory::View& view)
{
    const auto image = view.createComponentSnapshot (view.getLocalBounds());
    int tallest = 0;
    for (int x = 130; x < 640; ++x)
    {
        int run = 0;
        for (int y = 270; y < 360; ++y)
        {
            const auto p = image.getPixelAt (x, y);
            run = p.getRed() > 200 && p.getGreen() > 180 && p.getBlue() < 175 ? run + 1 : 0;
            tallest = juce::jmax (tallest, run);
        }
    }
    if (tallest < 5 || tallest > 12) return fail ("flat points " + juce::String (tallest) + " px high");
    return true;
}
// 9. Completion words that come after the token replace nothing but are recorded.
inline bool lateWords()
{
    at = "audit 9";
    auto s = audit::alone ("LEVEL", "+1.00 LU");
    s.loudness = std::array<double, 2> { -20.04, -19.96 };
    const auto view = face (2);
    auto run = real_run_1223::view();
    run.run = s.selection.origin.run;
    view->setAutoSnapshot (run);
    view->setSignalSnapshot (s);
    view->setMeasureStatusCaption (i18n::tr ("RESULT PENDING"));
    view->setMeasureFilePresentation (31);
    view->setMeasureStatusCaption (i18n::tr ("MEASUREMENT COMPLETE") + "  09:40:00");
    view->refreshResultRecord();
    const auto* sheet = audit::press (*view);
    if (sheet == nullptr) return fail ("not offered");
    const auto all = audit::words (*sheet);
    bool ok = true;
    if (all.contains (i18n::tr ("RESULT PENDING")) || ! all.contains (i18n::tr ("MEASUREMENT COMPLETE")))
        ok = fail ("the old pending words stay");
    if (! all.contains ("20.04 LUFS-M") || ! all.contains ("19.96 LUFS-M")) ok = fail ("LEVEL digits differ from the screen");
    return ok;
}
// 10. A list that can no longer be continued is not offered as one.
inline bool resumeGone()
{
    using measure_face::SessionStage;
    at = "audit 10";
    const auto view = face (0);
    auto run = real_run_1223::view();
    run.run = run.autoObservedRun = run.interruptedRun = 5;
    run.stage = SessionStage::stopped; run.status = "STOP"; run.ended = true; run.fileToken = 9;
    run.resumable = true;
    view->setAutoSnapshot (run);
    view->setMeasureFilePresentation (9);
    run.resumable = false;
    view->setAutoSnapshot (run);
    view->setMeasureFilePresentation (0);
    const auto* sheet = audit::press (*view);
    if (sheet == nullptr) return fail ("not offered");
    const auto all = audit::words (*sheet);
    bool ok = true;
    if (all.contains (i18n::tr ("Resume"))) ok = fail ("offers to continue a list that cannot be continued");
    if (all.contains (i18n::tr ("Results so far can be saved."))) ok = fail ("offers to save without a file");
    return ok;
}
// 5 (sky38). Each series has the columns its values mean.
inline bool columns()
{
    using namespace measure_face;
    at = "series columns";
    ResultRecord record;
    record.signal = audit::alone ("LEVEL x FREQ", "COMPLETE");
    record.signal.standaloneReceipt = 0;
    ResultSeries series;
    series.origin = record.signal.selection.origin; series.plan = record.signal.selection.plan;
    series.revision = series.trial = 1; series.qualified = true;
    series.metric = Metric::responseDb; series.unit = "dB"; series.reference = "POST / PRE"; series.band = "LEVEL x FREQ";
    SampleBin bin; bin.x = 1000.; bin.post = 1.5; bin.coherent = true; // as levelGrid: the difference alone
    series.bins.push_back (bin);
    record.signal.results.push_back (series);
    bool found = false;
    for (const auto& line : signalResultSheet (record).lines)
        if (line.kind == ResultSheetData::Kind::row)
            found = line.cells == juce::StringArray { "1000", "+1.500", "" };
    return found || fail ("a transfer value is not alone under POST / PRE without a reason");
}
#include "MeasureResultsSheetKept.h"
inline bool verify()
{
    bool ok = lateCause();
    ok = lateWords() && ok;
    ok = resumeGone() && ok;
    ok = columns() && ok;
    ok = figureDifferences() && ok;
    ok = soundLine() && ok;
    ok = saveFromList() && ok;
    ok = soundListSaves() && ok;
    ok = harmonicsKept() && ok;
    ok = oneStatusRow() && ok;
    ok = oneFaceAndWholeUnits() && ok;
    ok = noticeClearOfList() && ok;
    ok = muteNoticeClearOfFigure() && ok;
    ok = stoppedByUser() && ok;
    ok = numbersBeforeGuidance() && ok;
    ok = partialEverywhere() && ok;
    ok = resumeChosen() && ok;
    ok = finishedWithGaps() && ok;
    ok = differenceUnits() && ok;
    ok = listWords() && ok;
    ok = signs() && ok;
    ok = headerRow() && ok;
    return ok;
}
}
