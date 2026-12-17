#pragma once
#include "../src/HyphaMeasureSaveSheet.h"
#include "../src/HyphaMeasureOpen.h"
#include "../src/HyphaReferenceAppEntry.h"
#include "../src/HyphaTextStyle.h"
#include "../src/measure/MeasureLayout.h"
#include "../src/signal/ProductBlockMessage.h"
#include "TestTemporaryDirectory.h"

namespace hypha::tests
{
inline void verifyAppRematchRailAndIndependentShortfalls()
{
    const i18n::ScopedLanguage english (i18n::Language::english);
    using Snapshot = app_compare::PostAppSnapshot;
    Snapshot state;
    state.phase = Snapshot::Phase::listening;
    state.generation = 19; state.matchPercent = 100; state.hearingApp = true;
    state.hostLive = state.appSignal = state.twoMix = true;
    state.matchShortfallDb = .9f; state.initialAppGainDb = 2.1f; state.initialAppGainKnown = true;
    reference_ui::AppEntry app;
    const auto options = app.findChildWithID ("reference-app-options");
    KIRIN_REQUIRE (options != nullptr);
    for (const int width : { 300, 520, 760 })
    {
        const int footer = 320;
        const auto rail = app.layoutIn ({ 0, 0, width, 370 }, state, true, true, true, footer);
        KIRIN_REQUIRE (app.isVisible() && options->isEnabled() && ! rail.isEmpty());
        KIRIN_REQUIRE (app.getBottom() <= footer - 4 && app.getLocalBounds().contains (options->getBounds()));
    }
    KIRIN_REQUIRE (options->getTitle().containsIgnoreCase ("match again"));
    juce::String title, detail, level;
    auto flags = reference_ui::app_levels::present (state, true, true, true, true, title, detail, level);
    KIRIN_REQUIRE (flags.deficit && ! flags.peak && level.contains ("0.9") && detail.contains ("+2.1"));
    state.peakShortfallDb = 1.8f;
    flags = reference_ui::app_levels::present (state, true, true, true, true, title, detail, level);
    KIRIN_REQUIRE (flags.deficit && flags.peak && detail.contains ("0.9") && level.contains ("1.8"));
    state.matchPaused = true;
    flags = reference_ui::app_levels::present (state, true, true, false, true, title, detail, level);
    KIRIN_REQUIRE (! flags.deficit && ! flags.peak);
    // The Japanese reading distinguishes the initial discrepancy from current peak protection.
    {
        const i18n::ScopedLanguage japanese (i18n::Language::japanese);
        state.matchPaused = false; detail.clear(); level.clear();
        flags = reference_ui::app_levels::present (state, true, true, true, true, title, detail, level);
        KIRIN_REQUIRE (detail.contains (juce::String::fromUTF8 (u8"初回：アプリが 0.9 dB 小さい")));
        KIRIN_REQUIRE (level.contains (juce::String::fromUTF8 (u8"大きい所で 1.8 dB 小さい")));
    }
    state.phase = Snapshot::Phase::recovering;
    app.display (state);
    KIRIN_REQUIRE (! options->isEnabled());
}

inline void verifyLogicAutoSignalBlockCopy()
{
    using measure_face::MeasureLayout;
    using namespace signal_product;
    KIRIN_REQUIRE (logicAuName ("Logic Pro") && logicAuName ("Logic Pro X") && ! logicAuName ("Logic Remote"));
    KIRIN_REQUIRE (juce::String (nativePreparationBlock ("ROUTE", true)) == "BLOCKED LOGIC ROUTE");
    KIRIN_REQUIRE (juce::String (nativePreparationBlock ("ROUTE", false)) == "BLOCKED ADMISSION");
    KIRIN_REQUIRE (MeasureLayout::blockText ("BLOCKED AU LOGIC PLAYING") ==
        "Stop playback. On Stereo Out, use PRE then POST on an empty audio track instead");
    KIRIN_REQUIRE (! MeasureLayout::blockText ("BLOCKED AU NO CALLBACK").contains ("Stereo Out"));
    KIRIN_REQUIRE (MeasureLayout::blockText ("BLOCKED AU POSITION") != MeasureLayout::blockText ("BLOCKED AU RENDER CLOCK"));
    KIRIN_REQUIRE (MeasureLayout::blockText ("BLOCKED PLAYING") == "Stop DAW playback first");
    const i18n::ScopedLanguage japanese (i18n::Language::japanese);
    KIRIN_REQUIRE (i18n::tr (MeasureLayout::blockText ("BLOCKED AU LOGIC PLAYING")).contains ("Stereo Out"));
    KIRIN_REQUIRE (i18n::tr (MeasureLayout::blockText ("BLOCKED AU NO CALLBACK")).contains (
        juce::String::fromUTF8 (u8"停止中の処理が届きません")));
}

inline void verifyMeasureSaveSheetOneClickInSandbox()
{
    const i18n::ScopedLanguage japanese (i18n::Language::japanese);
    const auto dir = temporaryParent().getNonexistentChildFile ("measure-single-press", {}, false);
    KIRIN_REQUIRE (dir.createDirectory().wasOk());
    const auto path = dir.getChildFile ("Hypha-AUTO-fixture.hyphameasure");
    const auto csv = path.withFileExtension ("csv");
    measure_open::SaveSheet sheet;
    auto button = [&](const char* id) {
        auto* item = dynamic_cast<juce::Button*> (sheet.findChildWithID (id));
        KIRIN_REQUIRE (item != nullptr);
        return item;
    };
    auto* save = button ("measure-save-default");
    auto* change = button ("measure-save-other-location");
    unsigned writes = 0, choose = 0, cancels = 0;
    const juce::String json ("{\"schema\":\"hypha.auto.v2\"}\n"), contents ("value,unit\n-12,dB\n");
    sheet.onDefault = [&] {
        ++writes;
        auto target = path;
        KIRIN_REQUIRE (measure_file::writeNewAuto (&target,
            reinterpret_cast<const std::uint8_t*> (json.toRawUTF8()), json.getNumBytesAsUTF8(),
            reinterpret_cast<const std::uint8_t*> (contents.toRawUTF8()), contents.getNumBytesAsUTF8())
                == KIRIN_MEASURE_FILE_WRITTEN);
        sheet.dismiss();
    };
    sheet.onChoose = [&] { ++choose; sheet.dismiss(); };
    sheet.onCancel = [&] { ++cancels; sheet.dismiss(); };
    for (const int width : { 300, 520 })
    {
        sheet.present ({ 0, 0, width, 300 }, path, true);
        KIRIN_REQUIRE (save->isVisible() && save->isEnabled() && ! save->getBounds().intersects (change->getBounds()));
        text_style::ShownTextLog log;
        KIRIN_REQUIRE (sheet.createComponentSnapshot (sheet.getLocalBounds()).isValid());
        const auto words = log.texts().joinIntoString (" ");
        KIRIN_REQUIRE (words.contains (juce::String::fromUTF8 (u8"「書類」に保存")) && words.contains (path.getFileName()));
    }
    KIRIN_REQUIRE (! path.exists() && ! csv.exists());
    save->onClick();
    KIRIN_REQUIRE (writes == 1 && ! choose && ! cancels && ! sheet.isVisible());
    KIRIN_REQUIRE (path.loadFileAsString() == json && csv.loadFileAsString() == contents);
    save->onClick(); // already retired, no duplicate write.
    KIRIN_REQUIRE (writes == 1);
    sheet.onChoose = [&] { ++choose; sheet.dismiss(); };
    sheet.present ({ 0, 0, 520, 300 }, juce::File {}, false);
    KIRIN_REQUIRE (! save->isEnabled() && change->isEnabled());
    change->onClick();
    sheet.onCancel = [&] { ++cancels; sheet.dismiss(); };
    sheet.present ({ 0, 0, 520, 300 }, path, false);
    KIRIN_REQUIRE (sheet.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    KIRIN_REQUIRE (writes == 1 && choose == 1 && cancels == 1 && ! sheet.isVisible());
}
}
