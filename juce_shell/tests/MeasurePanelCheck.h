#pragma once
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

inline void verifyMeasurePanel()
{
    using ::require;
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
