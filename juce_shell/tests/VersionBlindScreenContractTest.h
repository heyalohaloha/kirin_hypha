#pragma once


// 2026-10-04（形式と見た目を PRE/POST Blind にそろえる。「結果を表示」は分かりにくかった）：
// REF の VERSION BLIND は LIVE BLIND と同じ部品・同じ置き方で窓全体に出る。
// 指示の文は LIVE BLIND と同じ（再生したまま 1 と 2 を切り替える → 聴き比べたら開示 → 開示した）で、「答え」とは
// 言わない。開示の前のボタンと読み上げは対応を言わず、開示の後は「1: V」「2: A」のようにそのまま切り替えられる。
#include "../src/HyphaLiveBlindComponent.h"
#include "../src/HyphaVersionBlindScreen.h"
#include "../src/HyphaVersionBlindPress.h"
#include "EditorReachabilityCheck.h"
#include "ShownLabelHeight.h"
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include <array>
#include <cmath>
#include <iostream>

namespace hypha::tests
{
inline void verifyVersionBlindScreen()
{
    const auto require = [] (bool value, const juce::String& what)
    {
        if (! value) { std::cerr << "Version Blind screen: " << what << '\n'; std::exit (1); }
    };
    using reference_ui::BlindPhase;
    {
        reference_ui::State stopped;
        stopped.separateComparisons = stopped.libraryReceived = stopped.versionArmable = true;
        stopped.osAccess = os_access::State::ready;
        stopped.comparisonSlot = 1; stopped.aWindowTarget = {1, 1};
        stopped.versionId = "version-1";
        require (reference_ui::canArmVersionBlind (stopped), "a stopped, selected V exposes START");
        auto stale = stopped; stale.transportPlaying = true; // heartbeat can outlive the last valid input block
        require (reference_ui::canArmVersionBlind (stale) && ! reference_ui::canStartBlind (stale),
                 "stale playing without instant readiness still admits a numbered wait");
        auto blank = stopped; blank.versionArmable = false;
        require (!reference_ui::canArmVersionBlind (blank), "an unprepared V cannot arm");
        auto bypass = stopped; bypass.playbackWait = reference_ui::PlaybackWait::postBypassed;
        require (!reference_ui::canArmVersionBlind (bypass), "a bypassed POST cannot arm");
        auto approval = stopped; approval.blindLowerAApprovalRequired = true;
        require (!reference_ui::canArmVersionBlind (approval), "START cannot approve lowering A");
        // Request lifetime/identity and END are exercised through the controller and renderer,
        // not a second fake owner on the screen.
        stopped.blindPhase = BlindPhase::starting; stopped.versionBlindArmed = true;
        const auto waiting = reference_ui::versionBlindScreen (stopped);
        require (!waiting.sourcesShown && waiting.endEnabled
                    && waiting.detail == "END cancels waiting"
                    && waiting.endTitle == "Cancel the pending Blind Compare.",
                 "waiting hides sources and describes END as cancellation, not a return");
        {
            i18n::ScopedLanguage japanese (i18n::Language::japanese);
            require (i18n::tr (waiting.endTitle) == juce::String::fromUTF8 (u8"Blind Compareの開始待ちを取り消します。"),
                     "the waiting cancellation announces its purpose in Japanese");
        }
        auto active = stopped;
        active.versionBlindArmed = false;
        active.blindPhase = BlindPhase::active;
        const auto playing = reference_ui::versionBlindScreen (active);
        require (playing.endTitle == "End Blind Compare and return to live A." && playing.detail == "END returns to A",
                 "an active comparison retains the return-to-A guidance");
        stopped.transportPlaying = true;
        stopped.playbackWait = reference_ui::PlaybackWait::postNotReporting;
        require (reference_ui::versionBlindScreen (stopped).instruction == "POST pending. Check DAW playback",
                 "the stale playing bit cannot promise A is sounding");
        stopped.playbackWait = reference_ui::PlaybackWait::unknown;
        stopped.versionStep = reference_ui::SourceStep::outsideVersion;
        require (reference_ui::versionBlindScreen (stopped).instruction == "Play within the song; A plays",
                 "the user knows where to restart to continue the same request");
        stopped.audibleComparisonSlot = 2;
        stopped.audibleHeard = true;
        const auto outsideWhileC = reference_ui::versionBlindScreen (stopped).instruction;
        require (outsideWhileC == "PLAY WITHIN THE SONG",
                 "K1: while C plays, the outside guidance takes priority without claiming A plays");
        {
            i18n::ScopedLanguage japanese (i18n::Language::japanese);
            require (i18n::tr (outsideWhileC) == juce::String::fromUTF8 (u8"曲の範囲内で再生"),
                     "K1: reuse the existing Japanese outside guidance");
        }
        stopped.audibleComparisonSlot = 1;
        stopped.versionStep = {};
        require (reference_ui::versionBlindScreen (stopped).instruction == "Preparing the sources",
                 "H1: an audible V is never described as A while waiting");
        stopped.audibleHeard = false;
        // POST callbacks idle while the request waits. Only the host's last explicit report differs.
        for (const bool explicitStop : { true, false })
        {
            auto idle = stopped;
            idle.audibleComparisonSlot = 0;
            idle.transportPlaying = ! explicitStop;
            idle.playbackWait = reference_ui::versionBlindWaitFor (
                reference_ui::playbackWaitFor (false, true, idle.transportPlaying, 0), true, explicitStop);
            const auto shown = reference_ui::versionBlindScreen (idle).instruction;
            require (shown == (explicitStop ? "Play the DAW to begin" : "POST pending. Check DAW playback"),
                     "an explicit host stop asks for Play; a lapsed playing report still waits for POST");
            {
                i18n::ScopedLanguage japanese (i18n::Language::japanese);
                require (i18n::tr (shown) != shown, "the idle wait reuses an existing Japanese line");
            }
        }
        require (reference_ui::versionBlindWaitFor (reference_ui::PlaybackWait::postBypassed, false, true)
                     == reference_ui::PlaybackWait::postBypassed
                 && reference_ui::versionBlindWaitFor (reference_ui::PlaybackWait::dawStopped, false, false)
                     == reference_ui::PlaybackWait::dawStopped,
                 "a bypassed POST and a live stopped report keep their own guidance");
        // A render-only AU still runs callbacks and provides a coordinate. It supplies
        // no positive stop fact, despite the default false in its playback field.
        auto renderOnly = stopped;
        renderOnly.audibleComparisonSlot = 0;
        renderOnly.transportPlaying = false;
        const auto positionOnly = reference_ui::playbackWaitFor (true, true, false, 0);
        renderOnly.playbackWait = reference_ui::versionBlindWaitFor (positionOnly, false, false, false);
        require (reference_ui::versionBlindScreen (renderOnly).instruction == "POST pending. Check DAW playback",
                 "render-only AU callback is not a stopped DAW during a numbered wait");
        renderOnly.playbackWait = reference_ui::versionBlindWaitFor (positionOnly, false, true, true);
        require (reference_ui::versionBlindScreen (renderOnly).instruction == "Play the DAW to begin",
                 "an explicit AU stop still asks for Play");
        // A reserved C refuses the press on any transport; an audible C only while the DAW is stopped.
        auto held = stopped;
        held.blindPhase = {}; held.versionBlindArmed = false; held.versionStep = {};
        held.audibleComparisonSlot = 0;
        held.transportPlaying = true; held.playbackWait = reference_ui::PlaybackWait::unknown;
        require (! reference_ui::versionBlindHeldByOtherRole (held), "a playing V page with no other role may press");
        held.pendingAudition.intentId = 7; held.pendingAudition.slot = 1;
        require (! reference_ui::versionBlindHeldByOtherRole (held), "a waiting V belongs to the press");
        held.pendingAudition.slot = 2;
        require (reference_ui::versionBlindHeldByOtherRole (held), "a C reservation refuses a playing press");
        held.transportPlaying = false;
        require (reference_ui::versionBlindHeldByOtherRole (held), "a C reservation refuses a stopped press");
        // The reserved C is not sounding (the output is A): neither language may call it active.
        for (const bool playing : { true, false })
        {
            held.transportPlaying = playing;
            const juce::String notice = reference_ui::versionBlindHeldNotice (held);
            i18n::ScopedLanguage japanese (i18n::Language::japanese);
            const auto shown = i18n::tr (notice);
            require (notice == "Press A in REF first" && ! notice.containsIgnoreCase ("active")
                     && shown != notice && ! shown.contains (juce::String::fromUTF8 (u8"試聴中")),
                     "a refused reservation asks for A in REF and never says an audition is active");
        }
        // A role kept by a timed-out START does not by itself prove it is sounding.
        {
            i18n::ScopedLanguage japanese (i18n::Language::japanese);
            const juce::String notice = reference_ui::versionBlindExpiredCrossRoleNotice (held, 2);
            require (notice == "Press A in REF first"
                     && ! i18n::tr (notice).contains (juce::String::fromUTF8 (u8"試聴中")),
                     "an expired START with a C reservation never calls it sounding");
        }
        held.pendingAudition = {};
        require (juce::String (reference_ui::versionBlindExpiredCrossRoleNotice (held, 2)) == "Press A in REF first",
                 "a stale C role alone cannot assert playback");
        held.transportPlaying = false;
        held.pendingAudition = {}; held.audibleComparisonSlot = 2;
        require (reference_ui::versionBlindHeldByOtherRole (held), "a stopped audible C refuses the press");
        require (juce::String (reference_ui::versionBlindHeldNotice (held)).startsWith ("C is active"),
                 "an audible C keeps its own notice");
        require (juce::String (reference_ui::versionBlindExpiredCrossRoleNotice (held, 2)).startsWith ("C is active"),
                 "an expired START can still identify C when it really is sounding");
        held.transportPlaying = true;
        held.audibleHeard = true;
        require (! reference_ui::versionBlindHeldByOtherRole (held), "a live press may take over an audible C");
    }
    {
        reference_ui::State atEnd;
        atEnd.blindPhase = BlindPhase::active;
        atEnd.blindOutsideSong = true;
        atEnd.transportPlaying = true; // A host without a stop callback still reports its last position.
        atEnd.playbackWait = reference_ui::PlaybackWait::postNotReporting;
        const auto waiting = reference_ui::versionBlindScreen (atEnd);
        require (waiting.instruction == "POST pending. Check DAW playback" && waiting.sourcesShown && !waiting.revealEnabled,
                 "An active trial beyond the song waits for a fresh POST report without losing its sources");
        atEnd.transportPlaying = false; // No getPosition report is not a stop.
        atEnd.blindPaused = reference_ui::versionBlindHostStopped (true, false);
        require (reference_ui::versionBlindScreen (atEnd).instruction == "POST pending. Check DAW playback",
                 "A missing transport report still waits for POST");
        atEnd.blindPaused = reference_ui::versionBlindHostStopped (true, true);
        require (reference_ui::versionBlindScreen (atEnd).instruction == "Play the DAW to continue",
                 "An explicit stop in the active trial still asks for Play after POST heartbeat expires");
        atEnd.transportPlaying = true;
        atEnd.blindPaused = reference_ui::versionBlindHostStopped (true, false);
        atEnd.playbackWait = reference_ui::PlaybackWait::unknown;
        require (reference_ui::versionBlindScreen (atEnd).instruction == "Play within the song; A plays",
                 "Fresh playback outside the song still tells the user where to resume");
    }
    enum Case { startingStopped, starting, none, pendingTwo, oneHeard, bothHeard, paused, outside, mediaWaiting, lowered,
                revealedV, revealedA, stopped, stoppedHeld, count };
    const auto stateFor = [] (int which)
    {
        reference_ui::State state;
        state.separateComparisons = true;
        state.transportPlaying = which != startingStopped && which != paused;
        state.blindPhase = which <= starting ? BlindPhase::starting
            : which == revealedV || which == revealedA ? BlindPhase::revealed
            : which >= stopped ? BlindPhase::invalidated : BlindPhase::active;
        state.activeBlindStimulus = which == oneHeard || which == pendingTwo ? 1
            : which == outside ? 0 : which > oneHeard && which <= revealedA ? 2 : 0;
        state.pendingBlindStimulus = which == pendingTwo ? 2 : 0;
        state.blindStimulusOneHeard = which >= oneHeard;
        state.blindStimulusTwoHeard = which >= bothHeard;
        state.blindPaused = which == paused;
        state.blindOutsideSong = which == outside;
        state.versionMediaWaiting = which == mediaWaiting;
        state.blindRequiredAAttenuationDb = which == lowered || which == stoppedHeld ? 4.2 : 0.0;
        state.blindOneIsComparison = which == revealedV;
        return state;
    };
    blind_ui::ScreenComponent view ("version-blind");
    live_blind_ui::Component live;
    blind_ui::ScreenComponent liveWithoutExtraRows ("live-no-extra-rows");
    const auto sharedControls = [&] (blind_ui::ScreenComponent& surface, const char* prefix)
    {
        std::array<juce::Rectangle<int>, 4> bounds;
        int index = 0;
        for (const auto* id : { "source-1", "source-2", "reveal", "end" })
        {
            const auto name = juce::String (prefix) + "-" + id;
            const auto* control = dynamic_cast<const juce::Button*> (surface.findChildWithID (name));
            require (control && control->isVisible() && control->isEnabled(), name + " is a live common action");
            const auto box = control->getBounds();
            require (!box.isEmpty() && surface.getLocalBounds().contains (box), name + " fits within the screen");
            bounds[index++] = box;
        }
        require (bounds[0].getHeight() >= 60 && bounds[0].getHeight() == bounds[1].getHeight()
                     && bounds[0].getY() == bounds[1].getY() && bounds[0].getRight() <= bounds[1].getX(),
                 juce::String (prefix) + " keeps the full, equal SOURCE targets in order");
        require (bounds[2].getHeight() == bounds[3].getHeight() && bounds[2].getY() == bounds[3].getY()
                     && bounds[2].getRight() <= bounds[3].getX() && bounds[0].getBottom() <= bounds[2].getY(),
                 juce::String (prefix) + " keeps REVEAL then END on an equal-height row below SOURCE");
        return bounds;
    };
    const auto button = [&view] (const char* id) { return dynamic_cast<juce::Button*> (view.findChildWithID (id)); };
    int cases = 0;
    for (auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        for (auto preset : observatory::sizePresets)
            for (int which = 0; which < count; ++which)
            {
                const auto state = stateFor (which);
                const auto screen = reference_ui::versionBlindScreen (state);
                view.setSize (preset.width, preset.height);
                view.setScreen (screen);
                auto* one = button ("version-blind-source-1");
                auto* two = button ("version-blind-source-2");
                auto* reveal = button ("version-blind-reveal");
                auto* end = button ("version-blind-end");
                require (one && two && reveal && end && view.findChildWithID ("version-blind-answer") == nullptr,
                         "the same controls as PRE/POST Blind, and no answer collection");
                const bool audition = state.blindPhase == BlindPhase::active || state.blindPhase == BlindPhase::revealed;
                require (one->isVisible() == audition && two->isVisible() == audition, "1 and 2 show while comparing");
                require (end->isVisible() && end->isEnabled(), "END is always there");
                const bool active = state.blindPhase == BlindPhase::active;
                require (reveal->isVisible() == active, "reveal stays visible during the comparison");
                require (reveal->isEnabled() == (active && state.blindStimulusOneHeard && state.blindStimulusTwoHeard
                                                && which != outside && which != mediaWaiting),
                         "reveal requires both sources heard and an in-song, available medium");
                if (which == pendingTwo) require (one->isEnabled() && ! two->isEnabled(), "a pending source waits");
                if (which == paused) require (! one->isEnabled() && ! two->isEnabled(), "paused sources wait for play");
                if (which == oneHeard) require (one->getToggleState() && ! two->getToggleState(), "the audible source is lit");
                // 指示の文：LIVE BLIND と同じ言葉で、「答え」とは言わない。
                const char* expected[] { "Play the DAW to begin", "Preparing the sources; A plays", "Try both sources while playing",
                                         "Try both sources while playing", "Try both sources while playing",
                                         "Reveal the sources when ready", "Play the DAW to continue", "Play within the song; A plays",
                                         "Checking the two sources. If this does not finish, press END and check the files in Kirin OS.", "Reveal the sources when ready", "Sources revealed; keep comparing",
                                         "Sources revealed; keep comparing", "Blind stopped; A plays", "Blind stopped; A plays" };
                require (screen.instruction == expected[which], "instruction " + juce::String (which));
                require (screen.title == (which == revealedV || which == revealedA ? "BLIND RESULT" : "VERSION BLIND"),
                         "the title reads like LIVE BLIND");
                require (screen.detail == (which == lowered || which == stoppedHeld
                                               ? juce::String ("Lowered 4.2 dB to avoid clipping; END restores it")
                                                                                      : juce::String ("END returns to A")),
                         "the line under the buttons says what END returns");
                if (language == i18n::Language::japanese)
                    for (const auto& text : { screen.instruction, screen.detail })
                        require (i18n::tr (text) != text, "Japanese for " + text);
                if (which == revealedV)
                    require (one->getButtonText() == "1: V" && two->getButtonText() == "2: A", "the result names V and A");
                if (which == revealedA)
                    require (one->getButtonText() == "1: A" && two->getButtonText() == "2: V", "the result names A and V");
                if (! (which == revealedV || which == revealedA))
                {
                    require (one->getButtonText() == "SOURCE 1" && two->getButtonText() == "SOURCE 2"
                                 && one->getTitle() == "SOURCE 1" && two->getTitle() == "SOURCE 2",
                             "before the reveal, nothing names A or V");
                    // 開示の前は、どちらの割り当てでも同じ画面になる（割り当てで変わる所があれば答えが漏れる）。
                    auto other = state;
                    other.blindOneIsComparison = ! state.blindOneIsComparison;
                    require (reference_ui::versionBlindScreen (other) == screen, "before the reveal, the screen is the same for both assignments");
                }
                for (int i = 0; i < view.getNumChildComponents(); ++i)
                {
                    auto* child = view.getChildComponent (i);
                    if (! child->isVisible()) continue;
                    require (view.getLocalBounds().contains (child->getBounds()) && ! child->getBounds().isEmpty(),
                             "every control stays in the editor");
                    for (int j = i + 1; j < view.getNumChildComponents(); ++j)
                        require (! view.getChildComponent (j)->isVisible()
                                     || ! child->getBounds().intersects (view.getChildComponent (j)->getBounds()), "no overlap");
                    if (auto* action = dynamic_cast<juce::TextButton*> (child))
                    {
                        const auto font = labelFont (presentation::forEditor (preset.width, preset.height), typography::TextRole::action);
                        require (text_style::shownWidth (font, action->getButtonText()) <= action->getWidth() - 12, "action fits whole");
                    }
                    if (auto* label = dynamic_cast<juce::Label*> (child))
                    {
                        const auto bounds = label->getBorderSize().subtractedFrom (label->getLocalBounds());
                        require (shownLabelHeight (*label) <= bounds.getHeight(), "instruction fits without truncation: " + label->getText());
                    }
                }
                if (which == bothHeard || which == lowered)
                {
                    live_compare::LiveBlindStatus active;
                    active.stage = live_compare::BlindStage::active;
                    active.trial.played = 3;
                    active.trial.selected = active.trial.audible = 2;
                    const auto post = static_cast<float> (std::pow (10.0, -state.blindRequiredAAttenuationDb / 20.0));
                    live.setSize (preset.width, preset.height);
                    live.setState (active, true, post);
                    require (live.screen().roundsShown && !screen.roundsShown,
                             "the asymmetric fixture uses the real LIVE rounds model");
                    const auto versionBounds = sharedControls (view, "version-blind");
                    sharedControls (live, "live-blind");
                    const auto liveReachable = editor_reachability::checkAtDisplayScales (live,
                        [&] (float scale, const juce::String& problem)
                        { require (false, "common LIVE actions at " + juce::String (scale) + ": " + problem); });
                    require (liveReachable >= 16, "four common LIVE actions are checked at every display scale");

                    if (which == lowered)
                    {
                        // The undecorated LIVE model is the matched active state: both sources heard,
                        // the same return level/wording, and neither surface has preference controls.
                        const auto matched = live_blind_ui::screenFor (active, true, post);
                        require (!matched.roundsShown && !matched.guessShown && !screen.guessShown
                                     && matched.instruction == screen.instruction && matched.detail == screen.detail,
                                 "matched active state has the same rows and message content");
                        liveWithoutExtraRows.setSize (preset.width, preset.height);
                        liveWithoutExtraRows.setScreen (matched);
                        require (versionBounds == sharedControls (liveWithoutExtraRows, "live-no-extra-rows"),
                                 "the same active state retains identical SOURCE, REVEAL and END coordinates");
                    }
                }
                // Every shown control is pressed and reached by Tab at each display scale (2026-10-18).
                editor_reachability::checkAtDisplayScales (view, [&] (float scale, const juce::String& problem)
                { require (false, "every VERSION BLIND control is reachable at " + juce::String (scale) + ": " + problem); });
                ++cases;
            }
    }
    // ボタンは processor の操作へつながり、失敗は Blind の画面の原因と直し方の行が言う（足元の知らせは Blind の画面に
    // 隠れる）。文に役や gain の手がかりを入れない。成功と END は知らせを消す。
    {
        blind_ui::ScreenComponent wired ("version-blind");
        int selected = 0, reveals = 0, ends = 0;
        bool selectWorks = false, revealWorks = false;
        reference_ui::VersionBlindNotice last;
        reference_ui::wireVersionBlindScreen (wired,
            { [&] (int stimulus) { selected = stimulus; return selectWorks; }, [&] { ++reveals; return revealWorks; }, [&] { ++ends; } },
            [&] (const reference_ui::VersionBlindNotice& notice) { last = notice; });
        const auto state = stateFor (bothHeard);
        wired.setSize (900, 600);
        wired.setScreen (reference_ui::versionBlindScreen (state));
        const auto press = [&wired] (const char* id)
        {
            auto* pressed = dynamic_cast<juce::Button*> (wired.findChildWithID (id));
            if (pressed == nullptr || ! pressed->onClick) return false;
            pressed->onClick();
            return true;
        };
        require (press ("version-blind-source-2") && selected == 2 && last.shown(), "a failed switch is told on the Blind screen");
        const auto told = reference_ui::versionBlindScreen (state, last);
        require (told.guidanceShown && told.cause == last.cause && told.recovery == last.recovery
                     && told.instruction == reference_ui::versionBlindScreen (state).instruction,
                 "the notice uses the cause and recovery lines and keeps the instruction");
        for (const auto& text : { last.cause, last.recovery })
        {
            require (! text.containsIgnoreCase ("dB") && ! text.containsWholeWord ("A") && ! text.containsWholeWord ("B")
                         && ! text.containsWholeWord ("V"), "no role or gain clue: " + text);
            i18n::ScopedLanguage japanese (i18n::Language::japanese);
            require (i18n::tr (text) != text, "Japanese for " + text);
        }
        selectWorks = true;
        require (press ("version-blind-source-1") && selected == 1 && ! last.shown(), "a switch that works clears the notice");
        require (press ("version-blind-reveal") && reveals == 1 && last.shown(), "a refused reveal says why on the Blind screen");
        for (const auto& text : { last.cause, last.recovery })
        {
            i18n::ScopedLanguage japanese (i18n::Language::japanese);
            require (i18n::tr (text) != text, "Japanese for " + text);
        }
        revealWorks = true;
        require (press ("version-blind-reveal") && reveals == 2 && ! last.shown(), "a reveal that works clears the notice");
        selectWorks = false;
        require (press ("version-blind-source-2") && last.shown() && press ("version-blind-end") && ends == 1 && ! last.shown(),
                 "END always reaches the processor and clears the notice");
        auto pending = stateFor (startingStopped);
        pending.versionBlindArmed = true;
        wired.setScreen (reference_ui::versionBlindScreen (pending));
        wired.setSize (600, 400);
        wired.setSize (900, 600);
        require (ends == 1 && wired.requestEnd() && ends == 2,
                 "a temporary resize does not cancel waiting and END still does");
    }
    std::cout << "Version Blind screen: PASS " << cases << " language/size/state cases\n";
}
}
