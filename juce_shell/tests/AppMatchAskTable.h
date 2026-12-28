#pragma once
#include "../src/HyphaReferenceAppEntry.h"

// APP の音量合わせ：状態ごとに「だれに再生を求めるか」と「何を押すか」を、試験の側の表で持つ。
// 期待は製品の判定（matchAsk ほか）を呼ばずに作り、製品の答え・メニュー・釦の説明をその表と照らす。
namespace hypha::tests
{
inline void verifyAppMatchAskTable (reference_ui::AppEntry& rail)
{
    using reference_guide_contract::require;
    using Snapshot = app_compare::PostAppSnapshot;
    using Daw = app_compare::DawPlaybackView;
    using Ask = app_compare::MatchAsk;
    // Rows: collected = neither / App / DAW / both (not accepted) / matched. Columns: sounding = none / DAW / App / both.
    // Letters for DAW playing, stopped, unknown: a = the App is asked, d = the DAW, b = both, - = nobody.
    static constexpr const char* running[5][4] {
        { "abd", "aaa", "ddd", "---" },
        { "ddd", "---", "ddd", "---" },
        { "aaa", "aaa", "---", "---" },
        { "abd", "---", "---", "---" },
        { "abd", "aaa", "ddd", "---" } };
    // The DAW does not run the plug-in: nothing arrives, whatever sounds.
    static constexpr const char* notRunning[5] { "dbd", "ddd", "dbd", "dbd", "dbd" };
    const Daw transports[] { Daw::playing, Daw::stopped, Daw::unknown };
    const struct { int collected; unsigned dawTicks, appTicks; int percent; } rows[] {
        { 0, 0, 0, 0 }, { 0, 40, 40, 40 }, { 1, 0, 100, 50 }, { 1, 40, 100, 70 }, { 2, 100, 0, 50 },
        { 2, 100, 40, 70 }, { 3, 100, 100, 99 }, { 4, 100, 100, 100 } };
    const auto tr = [] (const char* key) { return i18n::tr (key); };

    Snapshot app;
    app.twoMix = app.appFrameReceived = true;
    app.phase = Snapshot::Phase::matching;
    app.generation = 2; app.selectedPid = 99;
    const auto named = [&tr] (const char* key) { return tr (key).replace ("%1", tr ("Selected app")); };
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
    const i18n::ScopedLanguage scoped (language);
    for (const auto& row : rows)
    for (int sound = 0; sound < 4; ++sound)
    for (const bool live : { true, false })
    for (const bool paused : { false, true })
    for (const bool rejected : { false, true }) // DAW sound that is too quiet to count: it is asked, the meter still shows it
    for (int t = 0; t < 3; ++t)
    {
        // A paused match has lost its collected windows and is below 100.
        if (paused && (row.collected != 0 || row.dawTicks != 0)) continue;
        if (rejected && (! live || (sound & 1) == 0 || row.percent == 100)) continue;
        app.dawRejected = rejected;
        app.hostLive = live; app.matchPaused = paused;
        app.dawSignal = live && (sound & 1) != 0; app.appSignal = live && (sound & 2) != 0;
        app.dawTicks = static_cast<decltype (app.dawTicks)> (row.dawTicks);
        app.appTicks = static_cast<decltype (app.appTicks)> (row.appTicks);
        app.matchPercent = static_cast<decltype (app.matchPercent)> (row.percent);
        const char letter = (live ? running[row.collected][rejected ? sound & ~1 : sound] : notRunning[row.collected])[t];
        const bool askApp = letter == 'a' || letter == 'b', askDaw = letter == 'd' || letter == 'b';
        const bool collecting = live && ! paused && row.percent < 100;
        const auto transport = transports[t];
        const auto where = juce::String ("APP ask table: collected ") + juce::String (row.collected) + " ticks "
            + juce::String (row.dawTicks) + "/" + juce::String (row.appTicks) + " sound " + juce::String (sound)
            + (live ? " live" : " not running") + (paused ? " paused" : "") + " transport " + juce::String (t);

        const auto expectedAsk = letter == 'a' ? Ask::app : letter == 'd' ? Ask::daw : letter == 'b' ? Ask::both : Ask::none;
        require (app_compare::matchAsk (app, transport) == expectedAsk, where + ": the side asked");
        const auto marks = app_compare::matchRows (app, transport);
        require (marks.dawNext == askDaw && marks.appNext == (live && askApp), where + ": the rows marked next");
        require (marks.appDone == (collecting && row.appTicks == 100 && ! askApp)
                     && marks.dawDone == (collecting && row.dawTicks == 100 && ! askDaw), where + ": the rows ticked off");
        require (app_compare::matchAdvancing (app, transport) == (collecting && letter == '-'), where + ": the progress mark");

        const bool pressable = row.collected == 4 && live && (sound & 2) != 0;
        require (app_compare::offersInPlaceMatch (app) == pressable, where + ": Match levels is enabled only then");
        const char* menu = "";
        if (! pressable)
        {
            if (live && row.percent == 100) // only the app's sound is missing for Match levels
                menu = "Play the app, then match levels.";
            else if (paused)
                menu = letter == 'a' ? "Play the app, then press %1 to restart matching."
                     : letter == 'd' ? "Play the DAW, then press %1 to restart matching."
                     : letter == 'b' ? "Play the DAW and the app, then press %1 to restart matching."
                                     : "Press %1 to restart matching.";
            else if (row.percent < 100)
                menu = letter == 'a' ? "Play the app to continue matching."
                     : letter == 'd' ? "Play the DAW to continue matching."
                     : letter == 'b' ? "Play the DAW and the app to continue matching."
                     : row.collected == 1 ? "The level match is still running. Keep the DAW playing."
                     : row.collected == 2 ? "The level match is still running. Keep the app playing."
                     : row.collected == 3 ? "The level match is still running."
                                          : "The level match is still running. Keep both playing.";
            else
                menu = letter == 'a' ? "Play the app, then match levels."
                     : letter == 'd' ? "Play the DAW, then match levels."
                                     : "Play the DAW and the app, then match levels.";
        }
        require (juce::String (reference_ui::appMatchRefusal (app, transport)) == menu, where + ": menu reason " + menu);

        rail.setDawPlaybackView (transport); rail.display (app);
        auto* daw = dynamic_cast<juce::Button*> (rail.findChildWithID ("reference-app-daw"));
        auto* side = dynamic_cast<juce::Button*> (rail.findChildWithID ("reference-app-app"));
        require (daw != nullptr && side != nullptr, where + ": both buttons");
        require ((daw->getTooltip() != tr ("Listen to DAW.")) == askDaw, where + ": the DAW button asks only when the DAW is asked");
        const auto says = side->getTooltip();
        juce::String expected;
        if (paused)
        {
            require (side->isEnabled(), where + ": the APP button a paused match names can be pressed");
            expected = named (letter == 'a' ? "Check app playback and volume, then press %1. Or choose another app from Compare menu."
                            : letter == 'b' ? "Play the DAW and the app, then press %1 to restart matching"
                            : letter == '-' ? "Press %1 to restart matching"
                            : transport == Daw::stopped ? "Play the DAW, then press %1 to restart matching"
                            : transport == Daw::unknown ? "Check DAW playback and input, then press %1 to restart matching"
                                                        : "No DAW audio detected. Once it sounds, press %1 to restart matching");
        }
        else if (row.percent < 100)
        {
            if (letter == 'b') expected = tr ("Play the DAW and the app to continue matching.");
            else if (letter == 'a') expected = named ("Check that %1 is playing on this computer.");
            else if (letter == 'd')
                expected = tr (transport == Daw::stopped ? "Play the DAW"
                             : transport == Daw::unknown ? "Check DAW playback and input"
                             : row.dawTicks == 0 || row.dawTicks == 100 ? "No DAW audio detected for matching"
                                                                         : "Try a clearer DAW passage");
            else if (row.percent == 0 && rejected) expected = {};
            else if (row.percent == 0) expected = tr ("Waiting for measurement");
            else if (row.collected == 0) expected = tr ("Both sources detected. Output stays on DAW while matching.");
            else if (row.collected == 1) expected = tr ("The level match is still running. Keep the DAW playing.");
            else if (row.collected == 2) expected = tr ("The level match is still running. Keep the app playing.");
            else expected = named ("Checking %1 and DAW");
        }
        else if (askApp && live) expected = named ("Play in %1"); // a finished match, silent app
        require (expected.isEmpty() || says.contains (expected), where + ": APP button says " + says);
        if (row.percent < 100) // the menu item cannot be chosen until 100, so nothing may tell the user to press it
        {
            const auto unpressable = juce::String::fromUTF8 (u8"「音量合わせ」を押");
            require (! says.contains (unpressable) && ! tr (menu).contains (unpressable)
                         && ! says.contains ("then match levels") && ! juce::String (menu).contains ("then match levels"),
                     where + ": no press of a greyed item");
        }
    }
    }

    app.dawRejected = false;
    // A rematch that waits for the DAW: one next step everywhere, with the current listening side kept.
    app.matchPaused = false; app.hostLive = app.appSignal = true; app.dawSignal = false; app.matchPercent = 100;
    app.phase = Snapshot::Phase::listening; app.rematchQueued = app.rematchWaitsForDaw = true;
    for (const bool appHeard : { true, false }) // pressed while the DAW is what is heard: DAW still ends the wait
    for (const bool faint : { false, true })    // the DAW is silent, or sounds too quietly to count
    for (const auto transport : transports)
    {
        app.appChosen = app.hearingApp = appHeard; app.dawSignal = app.dawRejected = faint;
        const juce::String where ("waiting rematch: ");
        // A DAW that runs without sound that counts is not told to play.
        const bool runs = transport == Daw::playing;
        const char* const next = runs ? "Try a clearer DAW passage." : "Play the DAW to continue matching.";
        const char* const brief = runs ? "Try a clearer DAW passage" : "Play the DAW";
        require (app_compare::matchAsk (app, transport) == Ask::daw, where + "the DAW is asked");
        require (! app_compare::offersInPlaceMatch (app), where + "Match levels is not offered twice");
        require (juce::String (reference_ui::appMatchRefusal (app, transport)) == next,
                 where + "menu reason");
        rail.setDawPlaybackView (transport);
        rail.layoutIn ({ 0, 0, 588, 300 }, app, false, false, false);
        rail.display (app);
        auto* daw = dynamic_cast<juce::Button*> (rail.findChildWithID ("reference-app-daw"));
        auto* side = dynamic_cast<juce::Button*> (rail.findChildWithID ("reference-app-app"));
        require (daw->isEnabled(), where + "DAW ends the wait");
        require (daw->getTooltip() == tr (brief), where + "DAW button says " + daw->getTooltip());
        require (side->getTooltip().contains (tr (next)), where + "APP button says " + side->getTooltip());
        text_style::ShownTextLog shown;
        require (rail.createComponentSnapshot (rail.getLocalBounds()).isValid()
                     && shown.texts().contains (text_style::shownText (appHeard ? named ("Listening to %1") : tr (brief)))
                     && shown.texts().contains (text_style::shownText (tr (next)))
                     && shown.texts().contains (text_style::shownText (tr ("Waiting for measurement"))),
                 where + "page says " + shown.texts().joinIntoString (" | "));
    }
    app.rematchQueued = app.rematchWaitsForDaw = app.dawRejected = false;

    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    for (bool heard : { false, true })
    for (bool queued : { false, true })
    {
        const i18n::ScopedLanguage scoped (language);
        auto active = app;
        active.hearingApp = active.appChosen = heard;
        active.dawSignal = active.appSignal = active.initialAppGainKnown = true;
        active.rematchQueued = queued;
        active.rematchMeasuring = ! queued;
        active.rematchPercent = active.rematchDawTicks = active.rematchAppTicks = queued ? 0 : 37;
        active.directVolume = Snapshot::DirectVolume::handedOff;
        active.originalWindowTicksPerSource = app_compare::matchWindowTicks;
        active.matchShortfallDb = 1.4f;
        rail.setDawPlaybackView (Daw::playing);
        rail.layoutIn ({ 0, 0, 588, 300 }, active, false, false, false);
        rail.display (active);
        auto* side = dynamic_cast<juce::Button*> (rail.findChildWithID ("reference-app-app"));
        text_style::ShownTextLog shown;
        require (side && rail.createComponentSnapshot (rail.getLocalBounds()).isValid(), "rematch panel");
        const auto text = shown.texts().joinIntoString (" | ");
        const auto progress = queued ? tr ("Waiting for measurement") : tr ("Matching %1%").replace ("%1", "37");
        const auto next = tr (heard ? "The app keeps playing at its present level while both are measured."
                                    : "Playback continues at the current level while both sources are measured.");
        require (shown.texts().contains (text_style::shownText (heard ? named ("Listening to %1") : tr ("DAW selected")))
                 && shown.texts().contains (text_style::shownText (progress))
                 && side->getTooltip().contains (next) && side->getDescription().contains (next), "rematch: " + text);
        for (auto key : { "Both sources detected. Output stays on DAW while matching.", "Output while matching: DAW",
                          "The level match is still running. Keep the app playing.",
                          "The level match is still running. Keep the DAW playing.",
                          "The level match is still running. Keep both playing.",
                          "App volume changed", "Match levels again", "Level match updated" })
            require (! text.contains (text_style::shownText (tr (key))) && ! side->getDescription().contains (tr (key))
                     && ! side->getTooltip().contains (tr (key)), "rematch conflict: " + text);
    }

    // A finished match, DAW silent while it plays: the same words whether or not the App sounds, not "for matching".
    app.matchPaused = false; app.hostLive = true; app.dawSignal = false; app.matchPercent = 100;
    app.phase = Snapshot::Phase::listening; app.hearingApp = false;
    rail.setDawPlaybackView (Daw::playing);
    for (const bool appSounds : { true, false })
    {
        app.appSignal = appSounds;
        rail.layoutIn ({ 0, 0, 588, 300 }, app, false, false, false);
        rail.display (app);
        text_style::ShownTextLog shown;
        const auto image = rail.createComponentSnapshot (rail.getLocalBounds());
        require (image.isValid() && shown.texts().contains (text_style::shownText (i18n::tr ("No DAW audio. Check input"))),
                 "a silent DAW after matching is named without asking for a match: " + shown.texts().joinIntoString (" | "));
    }
    app.appSignal = true;

    // Paused and silent for over five seconds: the description names the same press as the page.
    const i18n::ScopedLanguage english (i18n::Language::english);
    app.phase = Snapshot::Phase::matching; app.matchPaused = true; app.hearingApp = false;
    app.generation = 3; app.matchPercent = 0; app.dawTicks = app.appTicks = 0;
    app.dawSignal = true; app.appSignal = false;
    rail.setDawPlaybackView (Daw::playing);
    rail.display (app);
    juce::Thread::sleep (5100);
    rail.display (app);
    auto* side = dynamic_cast<juce::Button*> (rail.findChildWithID ("reference-app-app"));
    require (side->getTooltip().contains (named ("Check app playback and volume, then press %1. Or choose another app from Compare menu.")),
             "a long paused silence keeps the press: " + side->getTooltip());
    app.matchPaused = false; app.generation = 2; app.matchPercent = 100; app.appSignal = true;
    app.phase = Snapshot::Phase::listening;
}
}
