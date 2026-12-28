// The six points of the 12-27 audit (sky33 R 1,3,4,5,6,7). Included by MeasureResultsSheetContract.h.
namespace audit
{
inline juce::String words (const measure_face::ResultSheetData& sheet)
{
    juce::String all = sheet.title + "\n";
    for (const auto& line : sheet.lines) all += line.cells.joinIntoString (" | ") + "\n";
    return all;
}
inline const measure_face::ResultSheetData* press (observatory::View& view)
{
    view.openResultSheet();
    auto* sheet = dynamic_cast<measure_face::ResultSheet*> (view.findChildWithID ("measure-results-sheet"));
    return sheet != nullptr && sheet->isVisible() ? &sheet->data() : nullptr;
}
// A real measurement-by-itself selection, with no series.
inline measure_face::SignalSnapshot alone (const juce::String& family, const juce::String& status)
{
    const auto real = real_run_1223::view();
    measure_face::SignalSnapshot s;
    for (const auto& point : real.points)
        if (point.selection.recipeCode == 11) { s.selection = point.selection; break; }
    s.selection.family = family;
    s.selection.edited = false;
    s.selection.segments.resize (1);
    s.selection.focus = 0;
    s.selection.segments.front().wave = measure_face::Wave::sine;
    s.selection.segments.front().hz = 1000.;
    s.selection.segments.front().peakDbfs = -18.;
    s.plans = { s.selection };
    s.standaloneReceipt = 77;
    s.status = status;
    s.pair = { "Mix bus", "Before chain", "pre-1", "project-a", "4" };
    return s;
}
inline std::unique_ptr<observatory::View> shownSignal (const measure_face::SignalSnapshot& s)
{
    auto view = face (2);
    auto run = real_run_1223::view();
    run.run = s.selection.origin.run;
    view->setAutoSnapshot (run);
    view->setSignalSnapshot (s);
    view->setMeasureFilePresentation (31);
    view->refreshResultRecord();
    return view;
}
// 1. Editing the plan after a reading rewrites neither its values nor its conditions.
inline bool editedPlan()
{
    at = "audit 1";
    auto s = alone ("LEVEL", "+1.00 LU");
    s.loudness = std::array<double, 2> { -20., -19. };
    const auto view = shownSignal (s);
    s.selection.segments.front().hz = 63.;
    s.plans = { s.selection };
    view->setSignalSnapshot (s); // the new plan arrives while the old receipt and LUFS are still there
    view->setMeasureFilePresentation (31);
    const auto* sheet = press (*view);
    if (sheet == nullptr) return fail ("not offered");
    const auto all = words (*sheet);
    if (all.contains ("63.0 Hz") || ! all.contains ("1000.0 Hz")) return fail ("new conditions beside the old values");
    return true;
}
// 3. The pair is the one of the reading; a new project or generation is said.
inline bool pairOfTheReading()
{
    at = "audit 3";
    auto s = alone ("LEVEL", "+1.00 LU");
    s.loudness = std::array<double, 2> { -20., -19. };
    const auto view = shownSignal (s);
    for (const auto& [project, generation] : { std::pair<const char*, const char*> { "project-b", "4" },
                                               std::pair<const char*, const char*> { "project-a", "5" } })
    {
        view->readResultContext = [project = juce::String (project), generation = juce::String (generation)] (std::uint64_t) {
            return juce::StringArray { "", "", "", "", "", "Renamed", "Other", "pre-1", project, generation }; };
        const auto* sheet = press (*view);
        if (sheet == nullptr) return fail ("not offered");
        const auto all = words (*sheet);
        if (! all.contains ("Before chain") || all.contains ("Renamed")) return fail ("names not those of the reading");
        if (! all.contains (i18n::tr ("Result from an earlier pair"))) return fail ("earlier pair not said");
        view->closeResultSheet();
    }
    return true;
}
// The load series as the product makes it: a Pink take, its sync marker inside the counted blocks.
inline measure_face::SignalSnapshot load (std::uint32_t rate, std::uint64_t programme, std::uint64_t sync, std::uint32_t block)
{
    using namespace measure_face;
    auto s = alone ("CPU", "COMPLETE");
    s.standaloneReceipt = 0;
    ObservedPoint p;
    for (const auto& point : real_run_1223::view().points)
        if (point.selection.recipeCode == 13) { p = point; break; }
    p.selection.recipeCode = 44; p.selection.family = "CPU"; p.selection.edited = false; p.selection.locked = true;
    p.selection.repeats = 3; p.selection.sampleRate = rate; p.selection.focus = 0;
    p.selection.segments.resize (1);
    p.selection.segments.front().wave = Wave::pink;
    p.selection.segments.front().frames = static_cast<std::uint32_t> (programme);
    p.trial = 5; p.measured = true;
    p.levels.emplace();
    const auto counted = signal_product::autoCpuExpectedBlocks (programme + sync, block);
    (*p.levels)[0] = { 1.234, 2.345, double (counted), double (block), double (rate) };
    (*p.levels)[1][0] = double (programme + sync);
    AutoSnapshot out;
    out.stage = SessionStage::complete; out.revision = 3;
    s.selection = p.selection;
    s.plans = { s.selection };
    signal_product::exposeLoad (out, s, p);
    return s;
}
// 4. The processing time uses the count the measuring side made, in the figure and in the list.
inline bool processingTime()
{
    using namespace measure_face;
    at = "audit 4";
    bool ok = true;
    // 44.1 kHz, 4 s of Pink and 4096 samples of sync: 88 blocks with it, 86 without.
    ResultRecord record;
    record.signal = load (44100, 176400, 4096, 2048);
    if (record.signal.results.size() != 2) return fail ("the product made no load series");
    auto all = words (signalResultSheet (record));
    if (! all.contains ("1.234") || all.contains (i18n::tr ("Fewer than 80 measurements")))
        ok = fail ("88 counted blocks shown as too few");
    if (all.contains ("P99") || ! all.contains (i18n::tr ("Longest"))) ok = fail ("longest called P99");
    for (const auto& line : signalResultSheet (record).lines)
        if (line.kind == ResultSheetData::Kind::columns && (line.cells.contains ("PRE") || ! line.cells.contains (i18n::tr ("Value"))))
            ok = fail ("one value shown as PRE and POST");
    {
        const auto view = shownSignal (record.signal);
        text_style::ShownTextLog shown;
        view->createComponentSnapshot (view->getLocalBounds());
        bool drawn = false;
        for (const auto& text : shown.texts())
            drawn = drawn || (text.contains ("P50  ") && text.contains ("%"));
        if (! drawn) ok = fail ("the figure shows no time for the same count");
    }
    record.signal = load (48000, 192000, 0, 1024);
    if (! words (signalResultSheet (record)).contains ("P99")) ok = fail ("P99 lost");
    return ok;
}
// 5. A measurement by itself that answers without a series is offered, with its words and values.
inline bool noSeries()
{
    at = "audit 5";
    const auto first = shownSignal (alone ("LEVEL x FREQ", "+1.50 dB / THD -90.00 dB / 20.0 kHz"));
    const auto* sheet = press (*first);
    if (sheet == nullptr) return fail ("difference and THD not offered");
    const auto pair = [sheet] (const juce::String& name) {
        for (const auto& line : sheet->lines) // the measured values stand before the pair names
            if (line.cells.size() == 2 && line.cells[0] == name) return line.cells[1];
        return juce::String(); };
    const auto minus = juce::String::fromUTF8 (u8"\u2212");
    bool ok = true;
    if (pair ("PRE") != minus + "18.00 dBFS") ok = fail ("sent value row: " + pair ("PRE"));
    if (pair ("POST") != minus + "16.50 dBFS") ok = fail ("returned value row: " + pair ("POST"));
    if (pair (juce::String::fromUTF8 (u8"POST − PRE")) != "+1.50 dB") ok = fail ("difference row");
    if (! pair ("THD").contains ("90.00 dB")) ok = fail ("THD row");
    auto worded = alone ("LEVEL x FREQ", "PINK LOW COHERENCE");
    worded.receiptWords = worded.status;
    const auto second = shownSignal (worded);
    if (press (*second) == nullptr) return fail ("words only not offered");
    return ok;
}
// 6 and 7. A SOUND gap says why, and the DAW's block is not called the device buffer.
inline bool soundWords()
{
    at = "audit 6/7";
    measure_face::ResultRecord record;
    record.context = { "2026-12-27 09:40:00", "REAPER", "VST3", "48000 Hz", "512 samples" };
    record.sound = sound_hero_cases::song (4., 0., true);
    record.sound.points[3].delta_lu = std::numeric_limits<double>::quiet_NaN();
    const auto sheet = measure_face::soundResultSheet (record);
    bool ok = true, gaps = false;
    for (const auto& line : sheet.lines)
    {
        if (line.kind != measure_face::ResultSheetData::Kind::row || ! line.cells.contains ("---")) continue;
        gaps = true;
        if (line.cells[line.cells.size() - 1] != i18n::tr ("Cannot confirm the difference for the same 400 ms"))
            ok = fail ("6: a gap without its reason");
    }
    if (! gaps) ok = fail ("6: no gap in the sample");
    const auto all = words (sheet);
    if (! all.contains (i18n::tr ("Processing block setting")) || all.contains (i18n::tr ("Buffer") + " |"))
        ok = fail ("7: block shown as the device buffer");
    return ok;
}
// Every point runs, so one failure does not hide the next.
inline bool verify()
{
    bool ok = editedPlan();
    ok = pairOfTheReading() && ok;
    ok = processingTime() && ok;
    ok = noSeries() && ok;
    ok = soundWords() && ok;
    return ok;
}
}
