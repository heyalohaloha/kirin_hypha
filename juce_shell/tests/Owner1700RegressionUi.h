#pragma once
#include "../src/HyphaMeasureSaveSheet.h"
#include "../src/HyphaMeasureOpen.h"
#include "../src/HyphaReferenceAppEntry.h"
#include "../src/HyphaTextStyle.h"
#include "../src/measure/MeasureLayout.h"
#include "../src/signal/ProductBlockMessage.h"
#include "TestTemporaryDirectory.h"
#include "ReferenceAppKeepCases.h"
#include "SaveWordsContract.h"

namespace hypha::tests
{
inline void verifyAppRematchRailAndIndependentShortfalls()
{
    verifyAppWaitKeepsUsableReference();
    const i18n::ScopedLanguage english (i18n::Language::english);
    using Snapshot = app_compare::PostAppSnapshot;
    Snapshot state;
    state.phase = Snapshot::Phase::listening;
    state.generation = 19; state.matchPercent = 100; state.hearingApp = true;
    state.hostLive = state.appFrameReceived = state.dawSignal = state.appSignal = state.twoMix = true;
    state.selectedPid = 42;
    state.matchShortfallDb = .9f; state.initialAppGainDb = 2.1f; state.initialAppGainKnown = true;
    state.originalWindowTicksPerSource = app_compare::matchWindowTicks;
    const app_compare::AppProtectionDisplay noCut; // H764: the current cut is a fact of its own, not of the snapshot
    const app_compare::AppProtectionDisplay cut { "Loud parts reduced by %1 dB", "APP peak ceiling: -1 dBTP", nullptr, 1.8f, true, false };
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
    KIRIN_REQUIRE (options->getTitle() == "Compare menu");
    KIRIN_REQUIRE (options->getDescription().contains ("EQ or spatial audio")
        && options->getDescription().contains ("does not read those settings"));
    KIRIN_REQUIRE (! options->getTitle().containsIgnoreCase ("match again"));
    state.awaitingAOutput = true;
    app.display (state);
    KIRIN_REQUIRE (options->getTitle() == "Compare menu"
        && ! options->getDescription().contains ("Match levels"));
    state.awaitingAOutput = false;
    app.display (state);
    juce::String title, detail, level;
    auto flags = reference_ui::app_levels::present (state, noCut, true, true, title, detail, level);
    KIRIN_REQUIRE (flags.deficit && ! flags.peak && level.contains ("0.9") && detail.contains ("+2.1"));
    flags = reference_ui::app_levels::present (state, cut, true, true, title, detail, level);
    KIRIN_REQUIRE (flags.deficit && flags.peak && title.contains ("0.9") && level.contains ("1.8"));
    state.matchPaused = true;
    flags = reference_ui::app_levels::present (state, noCut, true, false, title, detail, level);
    KIRIN_REQUIRE (flags.deficit && ! flags.peak); // the shortfall at match stays a fact while paused
    // The Japanese reading distinguishes the initial discrepancy from current peak protection.
    {
        const i18n::ScopedLanguage japanese (i18n::Language::japanese);
        { // Same APP entry a listener operates: selection can start a first match; a completed one reopens the options.
            reference_ui::AppEntry rail;
            auto first = state; first.phase = Snapshot::Phase::ready; first.matchPercent = 0;
            first.hearingApp = first.dawSignal = first.matchPaused = false;
            const auto side = dynamic_cast<juce::Button*> (rail.findChildWithID ("reference-app-app"));
            const auto opts = rail.findChildWithID ("reference-app-options");
            KIRIN_REQUIRE (side != nullptr && opts != nullptr);
            int starts = 0;
            rail.request = [&] (app_compare::PostAppAction action) { starts += int (action == app_compare::PostAppAction::start); };
            rail.layoutIn ({ 0, 0, 248, 180 }, first, false, false, false);
            const auto initial = juce::String::fromUTF8 (u8"音量合わせ");
            const auto compareMenu = juce::String::fromUTF8 (u8"比較メニュー");

            KIRIN_REQUIRE (side->isEnabled() && side->getTitle().contains (initial));
            side->onClick(); KIRIN_REQUIRE (starts == 1);
            first.phase = Snapshot::Phase::matching; first.matchPercent = 35; rail.display (first);
            KIRIN_REQUIRE (! side->isEnabled() && ! side->getTitle().contains (initial));
            first.phase = Snapshot::Phase::listening; first.matchPercent = 100; first.hearingApp = first.dawSignal = true; rail.display (first);
            KIRIN_REQUIRE (opts->isEnabled() && opts->getTitle() == compareMenu
                && opts->getDescription().contains (juce::String::fromUTF8 (u8"音量合わせ")));
            const auto items = reference_ui::compareMenuItems ("TEST ONLY app", true, true);
            juce::PopupMenu::MenuItemIterator item (items);
            int actionRows = 0; bool labelFound = false, headerNeverAction = false;
            while (item.next())
            {
                const auto& row = item.getItem();
                if (row.itemID == 1 || row.itemID == 2 || row.itemID == 4) ++actionRows;
                if (row.itemID == 4) labelFound = row.isEnabled && row.text == initial;
                if (row.itemID == 3) headerNeverAction = ! row.isEnabled && row.isTicked;
            }
            KIRIN_REQUIRE (actionRows == 3 && labelFound && headerNeverAction);
            const auto missing = reference_ui::compareMenuItems ({}, false, true);
            juce::PopupMenu::MenuItemIterator unavailable (missing);
            KIRIN_REQUIRE (unavailable.next() && unavailable.getItem().isSectionHeader && unavailable.getItem().itemID == 0); // never an action
            KIRIN_REQUIRE (unavailable.next() && unavailable.getItem().itemID == 4
                           && ! unavailable.getItem().isEnabled);
            first.awaitingAOutput = true; rail.display (first);
            KIRIN_REQUIRE (opts->getTitle() == compareMenu
                && ! opts->getDescription().contains (juce::String::fromUTF8 (u8"音量合わせ")) && starts == 1);
        }
        state.matchPaused = false; detail.clear(); level.clear();
        app.display (state);
        KIRIN_REQUIRE (options->getDescription().contains (juce::String::fromUTF8 (u8"空間オーディオ"))
            && options->getDescription().contains (juce::String::fromUTF8 (u8"設定を読み取りません")));
        flags = reference_ui::app_levels::present (state, cut, true, true, title, detail, level);
        KIRIN_REQUIRE (title.contains (juce::String::fromUTF8 (u8"音量合わせ時：アプリが 0.9 dB 小さいままです。")));
        KIRIN_REQUIRE (level.contains (juce::String::fromUTF8 (u8"大きい所を 1.8 dB 下げています。")));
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
    const auto windowsCopy = [] (bool win, unsigned mode, unsigned wrapper, const char* name,
                                const char* block, const char* rejection) {
        const auto* code = windowsStoppedSignalAlternative (win, mode, wrapper, name, block, rejection);
        return juce::String (code ? code : "");
    };
    KIRIN_REQUIRE (windowsCopy (true, 2, 2, "reaper64.exe", "BLOCKED REAPER FAMILY", "FAMILY")
                   == "BLOCKED WIN SIGNAL FAMILY");
    KIRIN_REQUIRE (windowsCopy (true, 2, 2, "Studio Pro.exe", "BLOCKED AU RENDER CLOCK", nullptr)
                   == "BLOCKED WIN SIGNAL CLOCK");
    KIRIN_REQUIRE (windowsCopy (true, 2, 2, "Studio One.exe", "BLOCKED STUDIO PRO DEVICE BUFFER", nullptr)
                   == "BLOCKED WIN SIGNAL BUFFER");
    for (const auto* name : {"REAPER Scanner", "Sonar.exe", "Cubase16.exe", "Logic Pro", ""})
        KIRIN_REQUIRE (windowsCopy (true, 2, 2, name, "BLOCKED ADMISSION", "FAMILY").isEmpty());
    for (const auto* code : {"BLOCKED PLAYING", "BLOCKED OUTPUT", "BLOCKED AAX TRANSPORT UNCONFIRMED",
                             "BLOCKED PAIR", "BLOCKED IDENTITY", "BLOCKED PLAN"})
        KIRIN_REQUIRE (windowsCopy (true, 2, 2, "REAPER", code, "FAMILY").isEmpty());
    KIRIN_REQUIRE (windowsCopy (false, 2, 2, "REAPER", "BLOCKED ADMISSION", "FAMILY").isEmpty());
    KIRIN_REQUIRE (windowsCopy (true, 2, 1, "REAPER", "BLOCKED ADMISSION", "FAMILY").isEmpty());
    for (const auto mode : {0u, 1u})
        KIRIN_REQUIRE (windowsCopy (true, mode, 2, "REAPER", "BLOCKED ADMISSION", "FAMILY").isEmpty());
    KIRIN_REQUIRE (juce::String (nativePreparationBlock ("ROUTE", true)) == "BLOCKED LOGIC ROUTE");
    const auto cubaseRead = MeasureLayout::blockText ("BLOCKED CUBASE READING PAIR");
    KIRIN_REQUIRE (cubaseRead.contains ("no re-pairing") && cubaseRead != MeasureLayout::blockText ("BLOCKED IDENTITY"));
    const auto logicTrack = MeasureLayout::blockText ("BLOCKED LOGIC ROUTE");
    KIRIN_REQUIRE (logicTrack.contains ("one empty software instrument track") && logicTrack.contains ("not Stereo Out")
        && logicTrack.contains ("wait for Start"));
    KIRIN_REQUIRE (juce::String (nativePreparationBlock ("ROUTE", false)) == "BLOCKED ADMISSION");
    KIRIN_REQUIRE (MeasureLayout::blockText ("BLOCKED AU LOGIC PLAYING") ==
        "Logic is playing. Stop playback. Select an empty software instrument track with PRE then POST, not Stereo Out.");
    KIRIN_REQUIRE (! MeasureLayout::blockText ("BLOCKED AU NO CALLBACK").contains ("Stereo Out"));
    KIRIN_REQUIRE (MeasureLayout::blockText ("BLOCKED AU POSITION") != MeasureLayout::blockText ("BLOCKED AU RENDER CLOCK"));
    // v21 replaced the short label with the reason, the action and the resume wait.
    KIRIN_REQUIRE (MeasureLayout::blockText ("BLOCKED PLUGIN INITIALISING").contains ("Preparing the plug-in"));
    const auto playing = MeasureLayout::blockText ("BLOCKED PLAYING");
    KIRIN_REQUIRE (playing.contains ("DAW is playing") && playing.contains ("Stop playback")
        && playing.contains ("wait for Start"));
    KIRIN_REQUIRE (juce::String (MeasureLayout::rejectedRequest (true)).startsWith ("AUTO"));
    KIRIN_REQUIRE (juce::String (MeasureLayout::rejectedRequest (false)).startsWith ("SIGNAL"));
    const i18n::ScopedLanguage japanese (i18n::Language::japanese);
    KIRIN_REQUIRE (i18n::tr (MeasureLayout::rejectedRequest (true)).startsWith ("AUTO")
        && i18n::tr (MeasureLayout::rejectedRequest (true)) != MeasureLayout::rejectedRequest (true));
    KIRIN_REQUIRE (i18n::tr (MeasureLayout::rejectedRequest (false)).startsWith ("SIGNAL"));
    for (const auto* code : { "BLOCKED CUBASE READING PAIR", "BLOCKED STUDIO NO RECENT PROCESSING",
                              "BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY", "BLOCKED AAX TRANSPORT UNCONFIRMED",
                              "BLOCKED VST CALLBACK SIZE CHANGING" })
    {
        const auto compact = MeasureLayout::compactBlockText (code);
        const auto action = MeasureLayout::autoInventoryBlockText (code);
        const auto compactJa = i18n::tr (compact), actionJa = i18n::tr (action);
        KIRIN_REQUIRE (compact.containsChar ('\n') && compactJa.containsChar ('\n') && compact != compactJa);
        KIRIN_REQUIRE (!action.containsChar ('\n') && !actionJa.containsChar ('\n') && action != actionJa);
        KIRIN_REQUIRE (MeasureLayout::blockText (code) != compact);
    }
    const auto playingJa = i18n::tr (playing);
    KIRIN_REQUIRE (playingJa != playing && playingJa.contains ("DAW") && playingJa.containsChar ('\n')
        && playingJa.contains (juce::String::fromUTF8 (u8"再生を停止"))
        && playingJa.contains (juce::String::fromUTF8 (u8"開始が有効になるまで待機")));
    for (const auto* code : {
             "BLOCKED HOST", "BLOCKED BUFFER", "BLOCKED REAPER DEVICE BUFFER",
             "BLOCKED REAPER AU DEVICE SOURCE", "BLOCKED SONAR DEVICE BUFFER", "BLOCKED BUFFER SOURCE",
             "BLOCKED STUDIO PRO DEVICE BUFFER", "BLOCKED CUBASE STOPPED TIMING", "BLOCKED CUBASE DEVICE BUFFER",
             "BLOCKED CUBASE GEOMETRY ONLY", "BLOCKED AAX PLAYBACK ENGINE", "BLOCKED AAX MAC OUTPUT BUFFER",
             "BLOCKED REAPER NO RECENT PROCESSING", "BLOCKED CUBASE NO RECENT PROCESSING", "BLOCKED STUDIO NO RECENT PROCESSING",
             "BLOCKED SONAR NO RECENT PROCESSING", "BLOCKED AAX TRANSPORT UNCONFIRMED", "BLOCKED AAX NO RECENT PROCESSING", "BLOCKED OS",
             "BLOCKED IDENTITY", "BLOCKED PAIR", "BLOCKED STOPPED PAIR",
             "BLOCKED PLAN", "BLOCKED OFFLINE RENDER", "BLOCKED OUTPUT",
             "BLOCKED ADMISSION", "BLOCKED POST", "BLOCKED MODE",
             "BLOCKED CLOCK", "BLOCKED AU LOGIC STOPPED CALLBACK", "BLOCKED LOGIC PRE CHECK NOT QUIET",
             "BLOCKED AU NO CALLBACK", "BLOCKED AU LOGIC BUFFER", "BLOCKED AU TRANSPORT",
             "BLOCKED AU POSITION", "BLOCKED AU RENDER CLOCK", "BLOCKED AU FORMAT",
             "BLOCKED NATIVE FORMAT CHANGED", "BLOCKED AU RECORDING OR BYPASS", "BLOCKED AU CLOCK PENDING",
             "BLOCKED AU INITIALISING", "BLOCKED PLAYING", "BLOCKED AU LOGIC PLAYING",
             "BLOCKED AU HOST IDENTITY", "BLOCKED AU SEPARATE PROCESS", "BLOCKED LOGIC ROUTE",
             "BLOCKED LOGIC PRE", "BLOCKED CONTROL", "BLOCKED PENDING" })
    {
        const auto en = MeasureLayout::blockText (code);
        const auto ja = i18n::tr (en);
        KIRIN_REQUIRE (en.isNotEmpty() && ! en.startsWith ("BLOCKED") && ja != en
            && ! ja.contains (juce::String::fromUTF8 (u8"ください")));
    }
    KIRIN_REQUIRE (i18n::tr (MeasureLayout::blockText ("BLOCKED AU LOGIC PLAYING")).contains ("Stereo Out"));
    KIRIN_REQUIRE (i18n::tr (MeasureLayout::blockText ("BLOCKED AU NO CALLBACK")).contains (
        juce::String::fromUTF8 (u8"停止中の処理が届きません")));
    KIRIN_REQUIRE (i18n::tr (MeasureLayout::blockText (logicStoppedRouteBlock)).contains (
        juce::String::fromUTF8 (u8"ソフトウェア音源トラック")));
    KIRIN_REQUIRE (i18n::tr (MeasureLayout::blockText (logicNonQuietBlock)).contains ("MIDI"));
}

inline void verifyMeasureSaveSheetOneClickInSandbox()
{
    const i18n::ScopedLanguage japanese (i18n::Language::japanese);
    const auto dir = temporaryParent().getNonexistentChildFile ("measure-single-press", {}, false);
    KIRIN_REQUIRE (dir.createDirectory().wasOk() || dir.createDirectory().wasOk()); // 同時に流れる試験が親を先に作った時の 2 回目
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
    auto* cancel = button ("measure-save-cancel");
    KIRIN_REQUIRE (change->getExplicitFocusOrder() == 1 && save->getExplicitFocusOrder() == 2
        && cancel->getExplicitFocusOrder() == 3);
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
        const auto squeezed = words.removeCharacters (" ");
        KIRIN_REQUIRE (squeezed.contains (juce::String::fromUTF8 (u8"「書類」に2つのファイルを保存します"))
            && words.contains (path.getFileName()));
        const auto purpose = juce::String::fromUTF8 (u8".hyphameasure は Kirin OS、.csv は表計算ソフトで開けます");
        KIRIN_REQUIRE (squeezed.contains (purpose.removeCharacters (" ")) && sheet.getDescription().contains (purpose));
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
    KIRIN_REQUIRE (sheet.getDescription().contains (juce::String::fromUTF8 (u8".hyphameasure は Kirin OS で開けます（CSV は作成しません）")));
    {
        const i18n::ScopedLanguage english (i18n::Language::english);
        sheet.resized();
        KIRIN_REQUIRE (sheet.getDescription().contains ("Open .hyphameasure in Kirin OS (no CSV)"));
        KIRIN_REQUIRE (i18n::tr ("Save measurement image (PNG only)") == "Save measurement image (PNG only)");
    }
    change->onClick();
    sheet.onCancel = [&] { ++cancels; sheet.dismiss(); };
    sheet.present ({ 0, 0, 520, 300 }, path, false);
    KIRIN_REQUIRE (sheet.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    KIRIN_REQUIRE (writes == 1 && choose == 1 && cancels == 1 && ! sheet.isVisible());
}
}
