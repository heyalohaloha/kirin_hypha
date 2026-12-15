#pragma once
#include <initializer_list>
#include "TestPathBudget.h"
#include "TestTemporaryDirectory.h"
#include "../src/HyphaMeasureLocalFile.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"

namespace hypha::tests
{
inline void verifyMeasureLocalWriter()
{
    using ::require;
    // The Rust test checks the complete document. This tests the real JUCE sink
    // separately with a small payload, including preservation of an existing file.
    const auto dir = temporaryParent().getNonexistentChildFile ("measure-output", {}, false);
    KIRIN_REQUIRE (dir.createDirectory().wasOk());
    auto path = dir.getChildFile ("Hypha-MEASURE-20000101-000000.json");
    auto wrong = path.withFileExtension ("txt");
    const juce::String sample ("{\"schema_version\":1}\n");
    const auto* bytes = reinterpret_cast<const std::uint8_t*> (sample.toRawUTF8());
    const auto size = sample.getNumBytesAsUTF8();
    KIRIN_REQUIRE (measure_file::writeNewJson (&wrong, bytes, size) == 0 && ! wrong.exists());
    KIRIN_REQUIRE (measure_file::writeNewJson (&path, bytes, size) == 1);
    KIRIN_REQUIRE (measure_file::writeNewJson (&path, bytes, 1) == 0);
    KIRIN_REQUIRE (path.loadFileAsString() == sample && dir.getNumberOfChildFiles (juce::File::findFiles) == 1);
    KIRIN_REQUIRE (removeFixtureDirectory (dir));
}

#include "MeasurePanelRenderCases.h"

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
    using ::require;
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
    view.setMeasureStatusCaption ("No approved test path. Use SOUND");
    KIRIN_REQUIRE (read().contains (juce::String::fromUTF8 (u8"試験音を使えません")));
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
