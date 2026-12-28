#pragma once
#include "MeasureTwoPressViews.h"
#include <iostream>

// Press 1: two quiet sounds. One question. Press 2: the rest runs by itself.
// A run that one press covers never shows the question.
namespace hypha::tests
{
inline bool verifySignalFormatInterruption()
{
    using Cause = signal_product::wait_cause::Cause;
    measure_face::SignalSnapshot take;
    take.resetForFormat();
    if (take.takeInterrupted || take.endCause) return false;
    take.startTake (71, false);
    take.resetForFormat();
    if (take.takeRequested || ! take.takeInterrupted || take.takeGeneration != 0
        || take.endCause != static_cast<std::uint8_t> (Cause::formatChange)) return false;
    take.resetForFormat();
    if (! take.takeInterrupted || take.endCause != static_cast<std::uint8_t> (Cause::formatChange)) return false;
    take.startTake (73, false);
    if (take.takeInterrupted || take.endCause) return false;
    take.endCause = static_cast<std::uint8_t> (Cause::witness);
    take.endChannels = 2;
    take.resetForFormat();
    take.resetForFormat();
    return take.takeInterrupted && take.endCause == static_cast<std::uint8_t> (Cause::witness)
        && take.endChannels == 2 && ! take.acceptsStopGeneration (73);
}
inline bool verifySignalStopAtQuestion()
{
    measure_face::SignalSnapshot take;
    for (bool clicked : { false, true })
    {
        take.startTake (71, false);
        if (take.acceptsStopGeneration (75)) return false;
        take.takeAction = 75; // The second offer, not yet pressed.
        if (! take.acceptsStopGeneration (75) || take.acceptsStopGeneration (74)) return false;
        if (clicked) take.takeStopGeneration = 75;
        if (! take.observeTakeInterruption (clicked ? 0 : 75) || ! take.takeInterrupted
            || take.takeRequested || take.observeTakeInterruption (75)) return false;
        take.startTake (79, false);
        if (take.observeTakeInterruption (75) || take.observeTakeInterruption (71)) return false;
    }
    return true;
}
inline bool verifyWithdrawnMeasureActions()
{
    using namespace two_press;
    juce::String notice;
    int calls = 0;
    auto view = show ({ "done", "COMPLETE", SessionStage::complete, false, true }, 600, 400);
    view->onActionNotice = [&] (const auto& text) { notice = text; };
    view->onMeasureSaveFile = [&] (auto) { ++calls; };
    view->onPlanChange = [&] (const auto&) { ++calls; };
    view->restoreMeasureMode (1);
    const auto changed = i18n::tr ("The choice changed. Press again.");
    for (auto id : { "measure-save-result", "measure-series", "measure-results-next", "measure-lock",
                     "measure-plan", "measure-wave", "measure-dbfs", "measure-hz", "measure-family-0" })
    {
        auto* b = dynamic_cast<juce::Button*> (view->findChildWithID (id));
        if (! b || ! b->onClick) return false;
        notice.clear();
        b->onClick();
        if (notice != changed || calls != 0) return false;
    }
    notice.clear();
    if (view->selectResult ({ 81, 1 }) || notice != changed) return false;
    auto pre = std::make_unique<observatory::View> (observatory::Role::pre);
    pre->onActionNotice = [&] (const auto& text) { notice = text; };
    pre->onStopPreTestSignal = [&] (auto generation) { ++calls; return generation == 73; };
    pre->setPreTestSignal (71, "Stop", "Stop");
    auto* stop = dynamic_cast<juce::Button*> (pre->findChildWithID ("measure-pre-test-signal-stop"));
    if (! stop || ! stop->onClick) return false;
    pre->setPreTestSignal (0, {}, {});
    notice.clear();
    stop->onClick();
    const auto ended = i18n::tr ("Nothing to stop here now. If it continues, stop it on POST.");
    if (calls || notice != ended) return false;
    pre->setPreTestSignal (71, "Stop", "Stop");
    notice.clear();
    stop->onClick();
    if (calls != 1 || notice != ended) return false;
    stop->setState (juce::Button::buttonDown);
    pre->setPreTestSignal (73, "Stop", "Stop");
    stop->setState (juce::Button::buttonNormal);
    notice.clear();
    stop->onClick();
    if (calls != 2 || notice != ended) return false;
    notice.clear();
    stop->onClick();
    return calls == 3 && notice.isEmpty();
}
inline bool verifyWithdrawnResponseChoices()
{
    juce::String notice;
    int actions = 0;
    auto view = two_press::show ({ "done", "COMPLETE", measure_face::SessionStage::complete, true }, 600, 400);
    view->onActionNotice = [&] (const auto& text) { notice = text; };
    view->onMeasureAbPin = [&] (auto, auto) { ++actions; };
    view->onMeasureAbViewChanged = [&] { ++actions; };
    view->setMeasureAb (71, {}, KIRIN_MEASURE_AB_READY);
    view->clearMeasureAbPresentation();
    const auto changed = i18n::tr ("The choice changed. Press again.");
    for (auto id : { "measure-response-pin-a", "measure-response-pin-b", "measure-response-ab" })
    {
        auto* b = dynamic_cast<juce::Button*> (view->findChildWithID (id));
        if (! b || ! b->onClick) return false;
        notice.clear();
        b->onClick();
        if (actions || notice != changed) return false;
    }
    notice.clear();
    view->selectMeasureAbFromMenu ({ 71, true, true, false }, KIRIN_MEASURE_AB_SLOT_A);
    return ! actions && notice == changed;
}
inline bool verifyTwoPressFaces()
{
    using namespace two_press;
    // Before a press the product only offers it: the session stage is idle.
    const Screen first { "first", u8"PRESS 1 · −60 dBFS", SessionStage::idle };
    const Screen quiet { "quiet", u8"POST MUTE 1 · −60 dBFS", SessionStage::measuring };
    const Screen checking { "checking", u8"CHECKING 2 · −40 dBFS", SessionStage::preparing };
    const Screen ask { "ask", u8"PRESS 3 · −20 dBFS", SessionStage::idle };
    const Screen loud { "loud", u8"POST MUTE 3 · −20 dBFS", SessionStage::measuring };
    const Screen body { "body", u8"POST MUTE 7 · 0 dBFS", SessionStage::measuring, false, true };
    const Screen done { "done", u8"COMPLETE", SessionStage::complete, false, true };
    Screen screens[] { first, quiet, checking, ask, loud, body, done, first, quiet, ask, loud, body };
    for (int i = 7; i < 12; ++i) screens[i].signal = true;
    constexpr int sizes[][2] { {300,200}, {600,400}, {900,600} };
    const auto pictures = juce::SystemStats::getEnvironmentVariable ("KIRIN_TWOPRESS_PICTURES", {});
    bool ok = true;
    int measured = 0;
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage current (lang);
        const bool japanese = lang == i18n::Language::japanese;
        const auto say = [japanese] (const char* en, const char* ja)
        { return juce::String::fromUTF8 (japanese ? ja : en); };
        const auto question = say (u8"Did the master meter stay still?", u8"マスターのメーターは動きませんでしたか？");
        const auto moved = say (u8"If it moved or you heard a sound, press Stop, then check sends and monitoring.", u8"動くか聞こえたら「停止」を押します。センドやモニターを見直します。");
        const auto waiting = say (u8"Checking with quiet sounds.", u8"小さな音で確認中です。");
        const auto watch = say (u8"Watch the master meter.", u8"マスターのメーターを見ます。");
        const auto stayed = say (u8"Start measurement", u8"測定開始");
        for (const auto& size : sizes)
            for (const auto& screen : screens)
            {
                const auto view = show (screen, size[0], size[1]);
                const juce::String name = juce::String (screen.signal ? "signal-" : "auto-") + screen.name
                    + (japanese ? "-ja-" : "-en-") + juce::String (size[0]);
                if (! pictures.isEmpty()) picture (*view, pictures, name);
                text_style::ShownTextLog log;
                view->createComponentSnapshot (view->getLocalBounds());
                const auto drawn = log.texts().joinIntoString ("").removeCharacters (" \n");
                const auto whole = [&drawn] (const juce::String& text) { return drawn.contains (text.removeCharacters (" ")); };
                const auto fail = [&] (const juce::String& what) {
                    std::cout << "TWOPRESS " << name << " " << what << " | " << log.texts().joinIntoString (" | ") << std::endl;
                    ok = false;
                };
                ++measured;
                for (const auto* old : { u8"PRESS", u8"BODY", u8"回目" })
                    if (drawn.contains (juce::String::fromUTF8 (old))) fail ("old words");
                auto* accept = dynamic_cast<observatory::Button*> (view->findChildWithID (screen.signal ? "measure-repeat" : "measure-auto-run"));
                auto* stop = view->findChildWithID (screen.signal ? "measure-signal-stop" : "measure-auto-stop");
                const juce::String kind (screen.name);
                if (kind == "ask")
                {
                    if (! whole (question) || ! whole (moved)) fail ("question or its hint is not whole");
                    if (accept == nullptr || ! accept->isVisible() || ! accept->isEnabled() || ! accept->isPrimary()
                        || accept->getButtonText() != stayed) { fail ("answer button is not offered"); continue; }
                    if (stop == nullptr || ! stop->isVisible()) { fail ("Stop is missing"); continue; }
                    if (! stop->isEnabled() || ! stop->isColourSpecified (juce::TextButton::textColourOffId))
                        fail ("Stop looks unusable");
                    const auto panel = askPanel (view->bodyBounds());
                    if (! panel.contains (accept->getBounds()) || ! panel.contains (stop->getBounds())) fail ("answers leave the panel");
                    if (accept->getBounds().intersects (stop->getBounds())) fail ("answers overlap");
                    if (accept->getWidth() < signalButtonWidth (view->presentationContext(), stayed, 44)) fail ("answer word is cut");
                }
                else
                {
                    if (drawn.contains (question.removeCharacters (" "))) fail ("question shown without a second press");
                    if (accept != nullptr && accept->isVisible() && accept->getButtonText() == stayed) fail ("answer offered early");
                }
                if (kind == "quiet" || kind == "checking")
                    if (! whole (waiting) || ! whole (watch)) fail ("quiet wait is not whole");
                if (kind == "first" && (accept == nullptr || (accept->isVisible()
                        && accept->getButtonText() != say (u8"Check −60 dBFS", u8"確認 −60 dBFS")))) fail ("first button");
                // A two-line notice takes its own row: the row of controls moves up with the body.
                view->setFeedback ("Confirmation is not ready.\nWait with playback stopped.");
                for (auto* child : view->getChildren())
                    if (child->isVisible() && child->getComponentID().startsWith ("measure-")
                        && child->getBounds().intersects (view->feedbackDetailsAnchor().getBounds()))
                        fail ("notice covers " + child->getComponentID());
            }
    }
    for (bool signal : { false, true })
    {
        Screen prompt = ask;
        prompt.signal = signal;
        auto view = show (prompt, 600, 400);
        auto* accept = dynamic_cast<juce::Button*> (view->findChildWithID (signal ? "measure-repeat" : "measure-auto-run"));
        auto* stop = dynamic_cast<juce::Button*> (view->findChildWithID (signal ? "measure-signal-stop" : "measure-auto-stop"));
        if (! accept || ! stop || ! accept->isEnabled() || ! stop->isEnabled()) return false;
        juce::String notice;
        int starts = 0, stops = 0;
        view->onActionNotice = [&] (const auto& text) { notice = text; };
        view->onMeasureRequest = [&] (const auto&) { ++starts; return true; };
        view->onSignalRequest = [&] (bool start, auto action, auto) {
            if (! start && action == 71) ++stops;
        };
        stop->onClick();
        if (stops != 1 || starts != 0) return false;
        view->setSignalControls (72, false, "BLOCKED PLAYING");
        notice.clear();
        accept->onClick();
        if (notice.isEmpty() || starts != 0) return false;
        notice.clear();
        view->restoreMeasureMode (1);
        if (notice != i18n::tr ("Mode changed. Start the checks again.") || starts != 0) return false;
        notice.clear();
        view->selectAutoResumeFromMenu();
        if (notice != i18n::tr ("The choice changed. Press again.") || starts != 0) return false;
    }
    std::cout << "TWOPRESS measured " << measured << (ok ? " ok" : " failed") << std::endl;
    return ok && measured == 72 && verifySignalFormatInterruption()
        && verifySignalStopAtQuestion() && verifyWithdrawnMeasureActions() && verifyWithdrawnResponseChoices();
}
}
