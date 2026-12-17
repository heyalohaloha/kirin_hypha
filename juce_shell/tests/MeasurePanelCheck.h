#pragma once
#include <initializer_list>
#include "TestPathBudget.h"
#include "Owner1700RegressionUi.h"
#include "TestTemporaryDirectory.h"
#include "../src/HyphaMeasureOpen.h"
#include "../src/HyphaFeedbackStrip.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include "../src/signal/ProductLevelSeries.h"
#include "../src/signal/ProductToneGroup.h"
#include "../src/signal/ProductStereoSeries.h"
#include "../src/signal/ProductMeasurementSeries.h"
#include "../src/signal/ProductAutoRows.h"
#include "../src/signal/ProductSpectralSeries.h"

namespace hypha::tests
{
inline void verifyMeasureLocalWriter()
{
    using ::require;
    // The Rust test checks the complete document. This tests the real JUCE sink
    // separately with a small payload, including preservation of an existing file.
    const auto dir = temporaryParent().getNonexistentChildFile ("measure-output", {}, false);
    KIRIN_REQUIRE (dir.createDirectory().wasOk());
    const auto unsuffixed = dir.getChildFile ("Hypha-MEASURE-20000101-000000");
    auto legacy = unsuffixed.withFileExtension ("json");
    auto path = measure_file::withResultExtension (unsuffixed);
    KIRIN_REQUIRE (path.hasFileExtension (".hyphameasure"));
    KIRIN_REQUIRE (measure_file::withResultExtension (path) == path);
    KIRIN_REQUIRE (measure_file::withResultExtension (legacy) == legacy);
    auto wrong = path.withFileExtension ("txt");
    const juce::String sample ("{\"schema_version\":1}\n");
    const auto* bytes = reinterpret_cast<const std::uint8_t*> (sample.toRawUTF8());
    const auto size = sample.getNumBytesAsUTF8();
    KIRIN_REQUIRE (measure_file::writeNewMeasureResult (&wrong, bytes, size) == 0 && ! wrong.exists());
    KIRIN_REQUIRE (measure_file::writeNewMeasureResult (&legacy, bytes, size) == 0 && ! legacy.exists());
    KIRIN_REQUIRE (measure_file::writeNewMeasureResult (&path, bytes, size) == KIRIN_MEASURE_FILE_WRITTEN);
    KIRIN_REQUIRE (measure_file::writeNewMeasureResult (&path, bytes, 1) == 0);
    KIRIN_REQUIRE (path.loadFileAsString() == sample && dir.getNumberOfChildFiles (juce::File::findFiles) == 1);
    auto autoPath = dir.getChildFile ("Hypha-AUTO-20000101-000000.hyphameasure");
    auto autoCsv = autoPath.withFileExtension ("csv");
    const juce::String autoSample ("{\"schema\":\"hypha.auto.v2\"}\n");
    const juce::String csv ("value,unit\n-12,dB\n");
    const auto* autoBytes = reinterpret_cast<const std::uint8_t*> (autoSample.toRawUTF8());
    const auto* csvBytes = reinterpret_cast<const std::uint8_t*> (csv.toRawUTF8());
    const auto writeAutoTo = [&] (juce::File& out)
    {
        return measure_file::writeNewAuto (&out, autoBytes, autoSample.getNumBytesAsUTF8(), csvBytes, csv.getNumBytesAsUTF8());
    };
    KIRIN_REQUIRE (writeAutoTo (legacy) == 0 && ! legacy.exists());
    KIRIN_REQUIRE (writeAutoTo (autoPath) == KIRIN_MEASURE_FILE_WRITTEN);
    KIRIN_REQUIRE (writeAutoTo (autoPath) == 0 && ! autoPath.withFileExtension ("json").exists());
    KIRIN_REQUIRE (autoPath.loadFileAsString() == autoSample && autoCsv.loadFileAsString() == csv);
    // native_path_budget.test.mjs forbids replaceWithText in owned tests: write new fixtures with one stream.
    const auto writeNew = [] (const juce::File& f, const juce::String& text)
    { juce::FileOutputStream s (f); return ! f.getSize() && s.openedOk() && s.writeText (text, false, false, "\n") && (s.flush(), s.getStatus().wasOk()); };
    auto blocked = dir.getChildFile ("existing-csv.hyphameasure");
    auto blockedCsv = blocked.withFileExtension ("csv");
    KIRIN_REQUIRE (writeNew (blockedCsv, "existing companion"));
    KIRIN_REQUIRE (writeAutoTo (blocked) == 0 && ! blocked.exists());
    KIRIN_REQUIRE (blockedCsv.loadFileAsString() == "existing companion");
    // The validly named CSV companion alone is never an alternate result.
    auto unlinkedResult = dir.getChildFile ("missing-with-csv.hyphameasure");
    auto unlinkedCsv = unlinkedResult.withFileExtension ("csv");
    KIRIN_REQUIRE (writeNew (unlinkedCsv, csv));
    KIRIN_REQUIRE (juce::String (measure_file::writeNotice (KIRIN_MEASURE_FILE_JSON_ONLY, true))
                   == "JSON saved. CSV could not be saved.");

    // Render the product notice on its normal POST MEASURE surface with a local
    // fixture, an injected launch, and the existing saved feedback as the before.
    const auto output = juce::SystemStats::getEnvironmentVariable ("KIRIN_MEASURE_OPEN_PANELS", {});
    using Notice = measure_open::SavedResultNotice;
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (lang);
        for (const auto width : { 300, 900 })
        for (const auto mode : { 0u, 1u, 2u })
        {
            const bool automatic = mode == 0;
            const auto& fileForMode = automatic ? autoPath : path;
            const auto& bytesForMode = automatic ? autoSample : sample;
            const auto* savedText = automatic ? Notice::savedAutoText : Notice::savedText;
            const auto* modeName = automatic ? "AUTO" : mode == 1u ? "SOUND" : "SIGNAL";
            observatory::View view (observatory::Role::post);
            view.setSize (width, width * 2 / 3);
            view.setVisible (true);
            view.setDomain (observatory::Domain::measure);
            view.restoreMeasureMode (mode);
            view.setMeasurePath (true, false, true);
            if (mode == 1u)
            {
                KirinMeasureSoundView sound {};
                sound.count = 1;
                sound.points[0] = { 0., -20., -16., 4. };
                view.setMeasureSound (sound, {}, "PRE -20.0   POST -16.0 LUFS-M");
                view.setMeasureFilePresentation (71);
            }
            else if (automatic)
            {
                measure_face::AutoSnapshot data;
                data.run = 11; data.revision = 4; data.fileToken = 71;
                data.stage = measure_face::SessionStage::complete;
                data.rows.push_back ({ "LOUDNESS", "-16.0 LUFS", {}, {}, {} });
                view.setAutoSnapshot (data);
                view.setMeasureFilePresentation (71);
            }
            FeedbackStrip baseline;
            baseline.setPresentationContext (presentation::forEditor (width, width * 2 / 3));
            view.addChildComponent (baseline);
            Notice notice;
            view.addChildComponent (notice);
            notice.anchorWithin (view.getLocalBounds());
            auto* open = dynamic_cast<juce::Button*> (notice.findChildWithID ("measure-open-in-kirin-os"));
            auto* close = dynamic_cast<juce::Button*> (notice.findChildWithID ("measure-close-saved-notice"));
            KIRIN_REQUIRE (open && close && ! notice.isVisible());
            int launches = 0;
            std::uint64_t ticket = 0;
            notice.onOpen = [&] (const juce::File& file, std::uint64_t id) {
                KIRIN_REQUIRE (file == fileForMode && file.loadFileAsString() == bytesForMode
                               && file != autoCsv);
                ++launches; ticket = id;
            };
            for (const std::uint8_t refused : std::array<std::uint8_t, 3> { KIRIN_MEASURE_FILE_STALE, KIRIN_MEASURE_FILE_JSON_ONLY, 0 })
                KIRIN_REQUIRE (! notice.showForWrite (refused, automatic, fileForMode) && ! notice.isVisible());
            KIRIN_REQUIRE (! notice.showForWrite (KIRIN_MEASURE_FILE_WRITTEN, automatic, legacy));
            open->onClick();
            KIRIN_REQUIRE (launches == 0);
            const auto render = [&] (const char* stage)
            {
                text_style::ShownTextLog log;
                const auto image = view.createComponentSnapshot (view.getLocalBounds());
                KIRIN_REQUIRE (image.isValid());
                if (output.isNotEmpty())
                {
                    const auto root = juce::File (output);
                    KIRIN_REQUIRE (root.createDirectory().wasOk());
                    const auto file = root.getChildFile (juce::String (lang == i18n::Language::japanese ? "JA-" : "EN-")
                                                        + juce::String (width) + "-" + modeName + "-" + stage + ".png");
                    KIRIN_REQUIRE (! file.exists());
                    juce::FileOutputStream stream (file);
                    KIRIN_REQUIRE (stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream));
                }
                return log.texts().joinIntoString (" ");
            };
            const auto renderToast = [&] (const char* text, const char* stage)
            {
                view.setFeedback (text);
                baseline.setFeedback (view.feedback());
                baseline.setBounds (baseline.boundsFor (view.statusStripBounds()));
                baseline.setVisible (view.statusStripFolded() && baseline.text().isNotEmpty());
                const auto words = render (stage);
                view.setFeedback ({});
                baseline.setVisible (false);
                return words;
            };
            KIRIN_REQUIRE (renderToast (savedText, "before").contains (i18n::tr (savedText)));
            if (automatic)
            {
                const auto* partial = measure_file::writeNotice (KIRIN_MEASURE_FILE_JSON_ONLY, true);
                const auto words = renderToast (partial, "csv-unavailable");
                KIRIN_REQUIRE (words.contains (i18n::tr (partial)) && ! notice.isVisible());
            }
            KIRIN_REQUIRE (notice.showForWrite (KIRIN_MEASURE_FILE_WRITTEN, automatic, fileForMode));
            KIRIN_REQUIRE (notice.isVisible() && open->isVisible() && open->isEnabled());
            KIRIN_REQUIRE (! open->getBounds().intersects (close->getBounds()));
            KIRIN_REQUIRE (view.getLocalBounds().contains (notice.getBounds()));
            const auto saved = render ("saved");
            KIRIN_REQUIRE (saved.contains (i18n::tr (Notice::openText)));
            KIRIN_REQUIRE (saved.contains (i18n::tr (savedText)));
            KIRIN_REQUIRE (launches == 0); // A successful save does not launch any app.
            open->onClick();
            open->onClick();
            KIRIN_REQUIRE (launches == 1 && ! open->isEnabled());
            notice.complete (ticket + 1, false);
            KIRIN_REQUIRE (open->isVisible()); // Another request cannot change this notice.
            notice.complete (ticket, false);
            KIRIN_REQUIRE (notice.isVisible() && ! open->isVisible());
            const auto failed = render ("cannot-open");
            KIRIN_REQUIRE (failed.contains (i18n::tr (savedText)));
            KIRIN_REQUIRE (failed.contains (i18n::tr (Notice::launchFailedText)));
            KIRIN_REQUIRE (failed.contains ("Lens") && failed.contains ("Hypha"));
            KIRIN_REQUIRE (failed.contains (lang == i18n::Language::japanese
                                              ? juce::String::fromUTF8 (u8"選べます。") : juce::String ("result.")));
            close->onClick();
            KIRIN_REQUIRE (! notice.isVisible());
            KIRIN_REQUIRE (notice.showForWrite (KIRIN_MEASURE_FILE_WRITTEN, automatic, fileForMode));
            open->onClick();
            notice.complete (ticket, true);
            KIRIN_REQUIRE (launches == 2 && ! notice.isVisible());
            KIRIN_REQUIRE (notice.showForWrite (KIRIN_MEASURE_FILE_WRITTEN, false,
                                                   dir.getChildFile ("missing.hyphameasure")));
            open->onClick();
            KIRIN_REQUIRE (launches == 2 && ! open->isVisible()); // Removed file never reaches platform.
            if (automatic)
            {
                KIRIN_REQUIRE (! notice.showForWrite (KIRIN_MEASURE_FILE_WRITTEN, true, unlinkedCsv));
                KIRIN_REQUIRE (notice.showForWrite (KIRIN_MEASURE_FILE_WRITTEN, true, unlinkedResult));
                open->onClick();
                KIRIN_REQUIRE (launches == 2 && ! open->isVisible()
                               && ! unlinkedResult.exists() && unlinkedCsv.loadFileAsString() == csv);
                KIRIN_REQUIRE (render ("missing-json-only-csv").contains (i18n::tr (Notice::launchFailedText)));
            }
        }
    }
    KIRIN_REQUIRE (path.loadFileAsString() == sample && autoPath.loadFileAsString() == autoSample
                   && autoCsv.loadFileAsString() == csv);
    KIRIN_REQUIRE (dir.getNumberOfChildFiles (juce::File::findFiles) == 5);
    KIRIN_REQUIRE (removeFixtureDirectory (dir));
}

#include "MeasurePanelRenderCases.h"

inline void verifyAutoCardSources()
{
    using ::require;
    using namespace measure_face;
    using namespace signal_product;
    AutoSnapshot a; std::vector<FloorUse> floor;
    HostEvidence host {}; host.rate = 48000; host.buffer = 128; host.wrapper = 2;
    const auto add = [&] (std::uint32_t kind, std::uint32_t ordinal, double peak, double value, std::uint32_t qualifier) {
        NativeResult p {};
        p.session = 10; p.ordinal = ordinal; p.plan = 100 + ordinal;
        p.receipt = 200 + ordinal; p.frames = 65536; p.digest[0] = 1;
        p.count = kind == 15 ? 6 : 3; p.total = 10; p.measured = ordinal;
        p.peak = peak; p.hz = 1000.; p.value = p.low = p.high = value;
        p.kind = kind; p.qualifier = qualifier; p.levels[0][2] = 20000.;
        KIRIN_REQUIRE (appendAuto (a, p, host, floor));
    };
    add (14, 1, -18., -2.16, 1);
    KIRIN_REQUIRE (! a.rows[5].origin.valid() && ! a.rows[5].reading.endsWith (" dB"));
    add (16, 2, -18., -1.54, 1);
    const auto loudness = a.rows[5].origin;
    const auto reading = a.rows[5].reading;
    add (17, 3, -18., -1.83, 1);
    KIRIN_REQUIRE (loudness.ordinal == 2 && reading == "-1.54 LU");
    KIRIN_REQUIRE (a.rows[5].origin == loudness && a.rows[5].reading == reading);
    const auto* peak = a.lookup ({ 10, 3 });
    KIRIN_REQUIRE (peak && peak->selection.recipeCode == 17 && peak->delta == -1.83);

    add (15, 4, -1.50, -2.20, 0);
    KIRIN_REQUIRE (a.rows[1].displayOnlySummary() && a.rows[1].reading == "-2.20 dB"
                   && ! a.lookup (a.rows[1].origin));
    add (27, 5, -18., -64.95, 1);
    add (28, 6, -6., -40.71, 1);
    add (11, 7, 0., -2.50, 4);
    KIRIN_REQUIRE (a.rows[3].reading.startsWith ("THD OUT OF RANGE"));
    auto corrected = a;
    const auto expose = +[] (const AutoSnapshot&, SignalSnapshot&) {};
    corrected.stage = SessionStage::complete; corrected.revision = 1;
    resultLinks (corrected, floor, expose);
    KIRIN_REQUIRE (corrected.rows[3].origin.ordinal == 6 && corrected.rows[3].reading == "-40.71 dB"
                   && corrected.rows[3].state == "THD -6 dBFS");
    corrected = a; corrected.stage = SessionStage::complete; corrected.revision = 1;
    corrected.points[4].levelFocus = 4; // Out-of-range result cannot displace the -18 dBFS witness.
    resultLinks (corrected, floor, expose);
    KIRIN_REQUIRE (corrected.rows[3].origin.ordinal == 5 && corrected.rows[3].reading == "-64.95 dB");
    corrected = a; corrected.stage = SessionStage::complete; corrected.revision = 1;
    corrected.points[4].selection.origin.run = 11; // Another run is never backfilled.
    corrected.points[3].trial = 0;
    resultLinks (corrected, floor, expose);
    KIRIN_REQUIRE (corrected.rows[3].reading == a.rows[3].reading && ! corrected.rows[3].origin.valid());
}

inline void verifyAutoInventorySizes()
{
    using ::require;
    using namespace measure_face;
    const auto output = juce::SystemStats::getEnvironmentVariable ("KIRIN_MEASURE_PANELS", {});
    const auto loud = juce::String::fromUTF8 (u8"ラウドネス");
    const auto reading = juce::String::fromUTF8 (u8"−18.969 LUFS");
    bool allShown = true;
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (lang);
        for (const int width : { 300, 375, 450 })
        {
            auto editor = std::make_unique<observatory::View> (observatory::Role::post);
            auto& view = *editor;
            view.setSize (width, width * 2 / 3);
            view.setVisible (true);
            view.setDomain (observatory::Domain::measure);
            view.restoreMeasureMode (0);
            MeasurePresentation data;
            auto& a = data.automatic;
            a.run = 1; a.revision = 1; a.stage = SessionStage::complete;
            for (int i = 0; i < 6; ++i)
                a.rows.push_back ({ MeasureLayout::inventoryTitle (i), {}, {}, {}, {} });
            ObservedPoint p;
            auto& s = p.selection;
            s.origin = { 1, 7 }; s.plan = 8; s.sampleRate = 48000;
            s.buffer = 512; s.repeats = 3; s.family = "LOUDNESS";
            s.segments = { { Wave::sine, 1000., 1000., -18., 48000, 1, "L/R" } };
            p.measured = p.coherent = true;
            a.points.push_back (p);
            a.rows.back() = { "LOUDNESS", "-18.969 LUFS", {}, s.origin, {} };
            a.rows.push_back ({ "TRUE PEAK", "-4.875 dBTP", {}, s.origin, {} });
            s.family = "LEVEL x FREQ";
            s.origin.ordinal = 8; s.plan = 9;
            a.points.push_back (p);
            a.decided = a.measured = 2;
            view.setAutoSnapshot (a);
            auto* next = dynamic_cast<juce::Button*> (view.findChildWithID ("measure-results-next"));
            KIRIN_REQUIRE (next && next->isVisible() && next->isEnabled());
            const auto layout = MeasureLayout (MeasureLayout::content (view.bodyBounds())).inventory (a.rows.size());
            KIRIN_REQUIRE (layout.pageSize() == 1);
            data.page = 5;
            for (int i = 0; i < data.page; ++i) next->onClick();
            const auto card = layout.row (0, 1);
            const auto centre = card.getCentre().toFloat();
            text_style::ShownTextLog log;
            const auto image = view.createComponentSnapshot (view.getLocalBounds());
            KIRIN_REQUIRE (image.isValid());
            if (output.isNotEmpty() && width < 450)
            {
                const auto root = juce::File (output).getChildFile ("autosmall");
                KIRIN_REQUIRE (root.createDirectory().wasOk());
                const auto path = root.getChildFile (juce::String (width == 300 ? "100" : "125")
                    + (lang == i18n::Language::japanese ? "-jp.png" : "-en.png"));
                KIRIN_REQUIRE (! path.exists());
                juce::FileOutputStream stream (path);
                KIRIN_REQUIRE (stream.openedOk() && juce::PNGImageFormat().writeImageToStream (image, stream));
            }
            // Record both sizes before reporting a missing caption on the unchanged baseline.
            const auto name = log.texts().indexOf (lang == i18n::Language::japanese ? loud : juce::String ("LOUDNESS"));
            const auto value = log.texts().indexOf (reading);
            if (name < 0 || value < 0) { allShown = false; continue; }
            const auto titleBox = log.areas()[std::size_t (name)];
            const auto valueBox = log.areas()[std::size_t (value)];
            KIRIN_REQUIRE (titleBox.getHeight() >= 12.f && valueBox.getHeight() >= 12.f);
            KIRIN_REQUIRE (! titleBox.intersects (valueBox) && ! card.intersects (next->getBounds()));
            KIRIN_REQUIRE (card.toFloat().contains (titleBox) && card.toFloat().contains (valueBox));
            KIRIN_REQUIRE (data.hitTestResult (centre, layout) == a.rows[5].origin);
            KIRIN_REQUIRE (! data.hitTestResult (next->getBounds().getCentre().toFloat(), layout));
            const auto tiny = MeasureLayout ({ 0, 0, 200, 72 }).inventory (a.rows.size());
            KIRIN_REQUIRE (! data.hitTestResult (tiny.row (0, 1).getCentre().toFloat(), tiny));
            // A drawable card must not make a hidden projection selectable.
            auto hidden = layout;
            const auto origin = layout.main.getCentre();
            hidden.chart = { origin.x, origin.y, 0, 0 };
            KIRIN_REQUIRE (! data.hitTestResult (origin.toFloat(), hidden));
            KIRIN_REQUIRE (data.hitTestResult (centre, hidden) == a.rows[5].origin);
            data.page = 0;
            KIRIN_REQUIRE (! data.hitTestResult (centre, layout));
            data.page = 5;
            a.rows[5].reading.clear();
            KIRIN_REQUIRE (! data.hitTestResult (centre, layout));
            a.rows[5].reading = reading;
            a.points[0].measured = false;
            KIRIN_REQUIRE (! data.hitTestResult (centre, layout));
        }
    }
    KIRIN_REQUIRE (allShown);
}

inline void verifyMeasurePanel()
{
    verifyAppRematchRailAndIndependentShortfalls();
    verifyLogicAutoSignalBlockCopy();
    verifyMeasureSaveSheetOneClickInSandbox();
    using ::require;
    verifyAutoCardSources();
    verifyAutoInventorySizes();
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
    view.setMeasureSound ({}, "Select PRE at top right, or add PRE to the track", "POST -16.0 LUFS-M");
    const auto solo = read();
    KIRIN_REQUIRE (solo.contains ("POST -16.0") && solo.contains (juce::String::fromUTF8 (u8"右上")));
    view.restoreMeasureMode (1);
    KirinMeasureSoundView sound {};
    sound.count = 1;
    sound.points[0] = { 0., -20., -16., 4. };
    view.setMeasureSound (sound, {}, "PRE -20.0   POST -16.0 LUFS-M");
    view.setMeasureFilePresentation (10);
    auto* save = find ("measure-save-result");
    KirinMeterSession meter {};
    meter.generation = 2;
    meter.measurement_epoch = 4;
    view.rememberSoundResult (10, "PRE -20.0   POST -16.0 LUFS-M", "12:34:56", meter);
    KIRIN_REQUIRE (read().contains ("12:34:56"));
    for (const int width : { 300, 375, 450, 600, 750, 900 })
    {
        view.setSize (width, width * 2 / 3);
        KIRIN_REQUIRE (save->isVisible() && ! save->getBounds().intersects (find ("measure-auto")->getBounds()));
    }
    KIRIN_REQUIRE (! view.showFinishedSound (11, meter));
    KIRIN_REQUIRE (view.showFinishedSound (10, meter));
    KIRIN_REQUIRE (read().contains (juce::String::fromUTF8 (u8"測定完了 12:34:56")));
    ++meter.generation;
    KIRIN_REQUIRE (! view.showFinishedSound (10, meter));
    --meter.generation;
    view.resumeSound();
    KIRIN_REQUIRE (! view.showFinishedSound (10, meter));
    view.restoreMeasureMode (2);
    KIRIN_REQUIRE (! save->isVisible() && ! view.acceptsMeasureFilePresentation (10));
    view.setMeasureStatusCaption ("Measurement is not ready. Use SOUND to check incoming audio");
    KIRIN_REQUIRE (read().contains (juce::String::fromUTF8 (u8"測定の準備を確認できません")) && ! read().contains ("not ready"));
    measure_face::SignalSnapshot bounded; // a floor bound follows the reason; the reason is still translated
    bounded.status = juce::String::fromUTF8 (u8"PARTIAL NEED PINK  < −144 dBFS");
    view.setSignalSnapshot (bounded);
    const auto boundedText = read();
    KIRIN_REQUIRE (boundedText.contains (juce::String::fromUTF8 (u8"一部欠測：要ピンク")) && ! boundedText.contains ("PARTIAL"));
    view.setSignalSnapshot ({});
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
    KirinMeasureAbView ab {};
    ab.current_count = 1;
    view.setMeasureAb (9, ab, KIRIN_MEASURE_AB_READY);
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
}
