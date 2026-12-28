// What the list shows is what it saves and keeps (sky45 5, 6). Included inside namespace followup.
// The SOUND list and its Save result are one reading: a newer one is shown before it is saved.
inline bool soundListSaves()
{
    at = "SOUND list save";
    const auto view = face (1);
    std::uint64_t asked = 0;
    view->onMeasureSaveFile = [&asked] (std::uint64_t token) { asked = token; };
    KirinMeterSession meter {}; meter.measurement_epoch = 5; meter.generation = 9;
    const auto deliver = [&] (std::uint64_t token, double delta) {
        const auto values = sound_hero_cases::song (delta, 0., false);
        view->setMeasureFilePresentation (token);
        view->setMeasureSound (values, {}, sound_hero_cases::summary (values));
        view->rememberSoundResult (token, sound_hero_cases::summary (values), "09:40:00", meter, values);
    };
    deliver (73, 4.);
    view->openResultSheet();
    auto* sheet = dynamic_cast<measure_face::ResultSheet*> (view->findChildWithID ("measure-results-sheet"));
    if (sheet == nullptr) return fail ("not opened");
    auto* save = dynamic_cast<juce::Button*> (sheet->findChildWithID ("measure-results-save"));
    if (save == nullptr || ! save->isVisible()) return fail ("no Save result in the list");
    const auto listed = audit::words (sheet->data());
    deliver (74, -2.);
    save->onClick();
    if (asked != 0) return fail ("saves a reading the list does not show");
    const auto note = i18n::tr ("The values were updated. Check them, then save.");
    const auto again = audit::words (sheet->data());
    if (! again.contains (note) || again == listed) return fail ("the newer reading is not shown first: " + again);
    save->onClick();
    return asked == 74 || fail ("the shown newer reading is not saved");
}
// HARMONICS answers by itself: its words and orders reach "View results".
inline bool harmonicsKept()
{
    using namespace measure_face;
    at = "harmonics kept";
    AutoSnapshot result; result.run = 5; result.revision = 1;
    ObservedPoint old;
    auto& plan = old.selection;
    plan.origin = { 5, 60 }; plan.plan = 7; plan.recipeCode = 28; plan.family = "HARMONICS"; plan.repeats = 3;
    plan.sampleRate = 48000; plan.buffer = 512; plan.segments = { { Wave::sine, 1000., 1000., -6., 48000 } };
    old.measured = old.coherent = true; old.trial = 1; old.spectrum.assign (32, {});
    result.points = { old };
    SignalSnapshot signal; signal.selection = plan; signal.status = "CHECKING"; signal.standaloneReceipt = 90;
    signal_product::NativeResult point;
    point.kind = 27; point.qualifier = 1; point.value = -60.; point.count = 3; point.plan = 7; point.receipt = 90;
    for (auto& row : point.curve) { row.fill (-80.); row[0] = 63.; }
    {
        const signal_product::ReceiptWords words { signal };
        signal_product::keepTone (result, signal, point, plan, 2,
            [] (const SignalSelection& a, const SignalSelection& b) { return a.plan == b.plan && a.origin == b.origin; });
    }
    if (! signal.receiptWords.startsWith ("THD ")) return fail ("no words kept: " + signal.receiptWords);
    if (signal.results.empty() || ! signal.results.front().matches (signal.selection)) return fail ("no orders kept");
    ResultRecord record; record.signal = signal; record.signal.status = signal.receiptWords;
    const auto all = audit::words (signalResultSheet (record));
    return (all.contains ("THD") && all.contains ("2000")) || fail ("the list lacks THD or the orders: " + all);
}
// Studio Pro, 12-27: one "Status" row; the receipt's numbers stand only as measured values.
inline bool oneStatusRow()
{
    using namespace measure_face;
    at = "one status row";
    ResultRecord record;
    record.signal = audit::alone ("LEVEL x FREQ", juce::String::fromUTF8 (u8"-6.00 dB / THD -80.00 dB / 20.00 kHz"));
    record.signal.receiptWords = record.signal.status;
    record.status = i18n::tr ("MEASUREMENT COMPLETE");
    int rows = 0;
    const auto sheet = signalResultSheet (record);
    for (const auto& line : sheet.lines)
        rows += line.cells.size() == 2 && line.cells[0] == i18n::tr ("Status") ? 1 : 0;
    return rows == 1 || fail ("Status rows: " + juce::String (rows) + "\n" + audit::words (sheet));
}
// Figures without kana are drawn as large as those beside kana, and a unit stays with its number.
inline bool oneFaceAndWholeUnits()
{
    using namespace measure_face;
    at = "one face, whole units";
    bool ok = true;
    const auto context = presentation::forEditor (900, 600);
    const auto face = nativeTextFontLike (labelFont (context, typography::TextRole::status, typography::Composition::visualization));
    const auto whole = juce::String::fromUTF8 (u8"値は 1234 / 20.00 kHz");
    for (int width = 60; width <= 240; width += 2)
        for (const auto& line : text_style::japaneseLines (boundUnits (whole), face, float (width)))
            if (line.trimStart().startsWith ("kHz") && face.getStringWidthFloat ("20.00 kHz") <= float (width))
                ok = fail ("kHz is alone on its line at " + juce::String (width));
    const i18n::ScopedLanguage scoped (i18n::Language::japanese);
    // A value without kana is as wide as the face of the lines beside it draws it.
    ResultSheet sheet;
    sheet.setSize (600, 200);
    ResultSheetData data;
    const juce::String digits ("8888888888888888");
    data.add (ResultSheetData::Kind::pair, { " ", digits });
    sheet.show (std::move (data), context, false);
    const auto image = sheet.createComponentSnapshot (sheet.getLocalBounds(), true, 4.f);
    const juce::Image::BitmapData pixels (image, juce::Image::BitmapData::readOnly);
    const auto plain = pixels.getPixelColour (image.getWidth() / 2, image.getHeight() - 40);
    int left = image.getWidth(), right = 0;
    for (int x = 600; x < image.getWidth() - 100; ++x)
        for (int y = 160; y < image.getHeight() - 40; ++y)
            if (pixels.getPixelColour (x, y).getBrightness() > plain.getBrightness() + 0.25f)
            { left = juce::jmin (left, x); right = juce::jmax (right, x); }
    const auto drawn = float (right - left) / 4.f, wanted = face.getStringWidthFloat (digits);
    if (std::abs (drawn - wanted) > wanted * 0.06f)
        ok = fail ("figures without kana are " + juce::String (drawn, 1) + " wide, not " + juce::String (wanted, 1));
    return ok;
}
// The saved notice never lies on the open list's Save result and Close.
inline bool noticeClearOfList()
{
    at = "saved notice";
    const auto view = face (1);
    KirinMeterSession meter {}; meter.measurement_epoch = 5; meter.generation = 9;
    const auto values = sound_hero_cases::song (4., 0., false);
    view->setMeasureFilePresentation (73);
    view->setMeasureSound (values, {}, sound_hero_cases::summary (values));
    view->rememberSoundResult (73, sound_hero_cases::summary (values), "09:40:00", meter, values);
    view->openResultSheet();
    auto* sheet = view->findChildWithID ("measure-results-sheet");
    if (sheet == nullptr) return fail ("not opened");
    measure_open::SavedResultNotice notice;
    notice.keepClearOf (view->resultSheetButtons());
    notice.anchorWithin (view->getLocalBounds());
    measure_file::WriteReceipt receipt;
    receipt.jsonDigest = juce::SHA256 ("x", 1);
    // Never written: the receipt alone is what the notice shows for a finished save.
    if (! notice.showForWrite (KIRIN_MEASURE_FILE_WRITTEN, false, juce::File::getSpecialLocation (juce::File::tempDirectory)
            .getChildFile ("Hypha-MEASURE-SIGNAL-20261227-175803.hyphameasure"), receipt)) return fail ("no notice to show");
    for (const char* id : { "measure-results-save", "measure-results-close" })
        if (auto* press = sheet->findChildWithID (id); press != nullptr && press->isVisible()
            && notice.getBounds().intersects (view->getLocalArea (sheet, press->getBounds())))
            return fail (juce::String ("the notice covers ") + id);
    return ! notice.getBounds().isEmpty() || fail ("no notice");
}
inline void withSeries (measure_face::SignalSnapshot& s)
{
    using namespace measure_face;
    ResultSeries series;
    series.origin = s.selection.origin; series.plan = s.selection.plan;
    series.revision = series.trial = 1; series.qualified = true;
    series.metric = Metric::responseDb; series.unit = "dB"; series.reference = "POST / PRE"; series.band = "LEVEL x FREQ";
    SampleBin bin; bin.x = 1000.; bin.post = -6.; bin.coherent = true;
    series.bins.push_back (bin);
    s.results.push_back (series);
}
// "POST is muted" after a SIGNAL take never lies on the figure or the lower row.
inline bool muteNoticeClearOfFigure()
{
    using namespace measure_face;
    at = "mute notice";
    struct Muted
    {
        bool signalMuteWaiting() const { return true; }
        bool signalMuteEndsOnPlay() const { return false; }
        bool signalOutputMuted() const { return true; }
        bool releaseSignalMute() { return true; }
        const char* signalProductReleaseHint() const { return ""; }
    } muted;
    auto s = audit::alone ("LEVEL x FREQ", "-6.00 dB / THD -80.00 dB / 20.00 kHz");
    s.viewingPlan = false;
    s.receiptWords = s.status;
    withSeries (s); // as in Studio Pro: a figure series brings the PLAN button into the row
    const auto view = audit::shownSignal (s);
    // Studio Pro's button row had no free stretch for the button: stand something across it.
    juce::Component full;
    view->addAndMakeVisible (full);
    full.setBounds (view->bodyBounds().reduced (8).removeFromTop (26));
    TextLookAndFeel words;
    juce::Component editor;
    editor.setLookAndFeel (&words);
    editor.setSize (view->getWidth(), view->getHeight());
    editor.addAndMakeVisible (*view);
    SignalMuteNotice notice;
    notice.attach (editor, muted, true, *view);
    for (int tick = 0; tick < 25 && ! notice.isVisible(); ++tick)
    {
        juce::Thread::sleep (110);
        juce::Timer::callPendingTimersSynchronously();
    }
    if (! notice.isVisible()) return fail ("never shown");
    const auto place = notice.getBounds().transformedBy (notice.getTransform());
    const auto figure = MeasureLayout::content (view->bodyBounds());
    juce::String over;
    if (place.intersects (figure)) over = "on the figure " + figure.toString();
    // Its words are one whole line, and no footer button is half under it.
    if (notice.getHeight() < 24) over = "too low for its words";
    for (auto* child : view->getChildren())
        if (child != &full && child->isVisible() && child->getBounds().intersects (place)) over = "on a button " + child->getBounds().toString();
    editor.removeChildComponent (view.get());
    editor.removeChildComponent (&notice);
    editor.setLookAndFeel (nullptr);
    return over.isEmpty() || fail (over + ", notice " + place.toString() + " footer " + view->footerBounds().toString());
}
