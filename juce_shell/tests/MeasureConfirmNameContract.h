#pragma once
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryButton.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include "MeasureAutoFaceSizesContract.h"
#include <iostream>
#include <memory>

// The button a confirmation sentence names is the button on screen, in the words it shows:
// on the face, in the hover help, for the screen reader and in the notice.
namespace hypha::tests
{
inline bool verifyConfirmNames()
{
    using namespace measure_face;
    struct State { const char* name; const char* status; bool cut, continuing, signal, preparing = false; };
    constexpr State states[] {
        { "cut", "PRESS 1", true, true, false },
        { "continued list, still preparing", "PRESS 1", true, true, false, true },
        { "cut, partial result on screen", "PARTIAL", true, true, false },
        { "after Start over", "PRESS 1", true, false, false },
        { "before the first press", "PRESS 1", false, false, false },
        { "second press", "PRESS 3", false, false, false, true },
        { "second press of a continued list", "PRESS 3", true, true, false, true },
        { "SIGNAL first press", "PRESS 1", false, false, true },
        { "SIGNAL second press", "PRESS 3", false, false, true } };
    constexpr int sizes[][2] { {900,600}, {1200,800} };
    bool ok = true;
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage current (lang);
        const bool japanese = lang == i18n::Language::japanese;
        for (const auto& size : sizes)
            for (const auto& state : states)
            {
                const auto view = std::make_unique<observatory::View> (observatory::Role::post);
                view->addToDesktop (juce::ComponentPeer::windowIsTemporary); // Start is offered only to a window on screen
                view->setVisible (true);
                view->setSize (size[0], size[1]);
                view->setDomain (observatory::Domain::measure);
                view->restoreMeasureMode (state.signal ? 2 : 0);
                view->setMeasurePath (true, false, true);
                view->onSignalRequest = [] (bool, auto, auto) {};
                view->onMeasureRequest = [] (const auto&) { return false; };
                view->onMeasureSaveFile = [] (auto) {};
                juce::String notice;
                view->onActionNotice = [&notice] (const juce::String& text) { notice = text; };
                view->restoreAutoPlan (0);
                view->syncProductPanel (true);
                view->readProductSnapshots = [] (auto&, auto&) { return false; }; // as the product: a reader is bound
                const auto status = juce::String (state.status) == "PRESS 3" ? juce::String::fromUTF8 (u8"PRESS 3 · −20 dBFS")
                    : juce::String (state.status) == "PRESS 1" ? juce::String::fromUTF8 (u8"PRESS 1 · −60 dBFS")
                    : juce::String ("PARTIAL 5 OF 34");
                view->setSignalControls (71, true);
                auto shot = auto_face_sizes::filled (state.preparing ? SessionStage::preparing : SessionStage::stopped);
                if (state.cut)
                {
                    shot.status = status; shot.interruptedRun = 81; shot.fileToken = 71;
                    shot.resumable = true; shot.continuing = state.continuing;
                }
                else { shot = {}; shot.status = status; }
                if (state.signal)
                {
                    AutoSnapshot held; held.run = 81;
                    view->setAutoSnapshot (held);
                    SignalSnapshot plan;
                    plan.status = status;
                    plan.selection.origin = { 81, 1 }; plan.selection.plan = 91; plan.selection.sampleRate = 48000;
                    plan.selection.buffer = 256; plan.selection.repeats = 1; plan.selection.host = "UI fixture";
                    plan.selection.format = "VST3"; plan.selection.family = "RESPONSE";
                    plan.selection.segments.push_back ({ Wave::sine, 1000.0, 1000.0, -18.0, 4800, 0, "L/R" });
                    plan.plans.push_back (plan.selection);
                    view->setSignalSnapshot (plan);
                }
                else
                {
                    view->setAutoSnapshot (shot);
                    view->setMeasureFilePresentation (shot.fileToken);
                }
                // The start is offered after one second of looks less than 250 ms apart (observeOffer). A look this machine
                // took later than that starts the second again, so only looks in time are counted.
                const auto clock = [] { return juce::Time::getMillisecondCounterHiRes(); };
                auto lastLook = clock();
                int inTime = 0;
                for (int look = 0; inTime < 13 && look < 200; ++look)
                {
                    juce::Thread::sleep (100);
                    const auto before = clock();
                    view->setSignalControls (71, true);
                    inTime = clock() - lastLook < 250.0 ? inTime + 1 : 0;
                    lastLook = before;
                }
                auto* button = dynamic_cast<observatory::Button*> (view->findChildWithID (state.signal ? "measure-repeat"
                                                                                                        : "measure-auto-run"));
                const auto fail = [&] (const juce::String& what) {
                    std::cerr << "confirm name " << what << " : " << state.name << " at " << size[0]
                              << (japanese ? " ja : " : " en : ") << (button != nullptr ? button->getButtonText() : juce::String())
                              << " | " << (button != nullptr ? button->getTooltip() : juce::String()) << '\n';
                    ok = false;
                };
                if (inTime < 13) { fail ("this machine never looked for one second in time (nothing about the button is known)"); continue; }
                if (button == nullptr || ! button->isVisible() || ! button->isEnabled()) { fail ("button not offered"); continue; }
                // Only the first offer names the starting level.
                text_style::ShownTextLog log;
                view->createComponentSnapshot (view->getLocalBounds());
                const auto drawn = log.texts().joinIntoString ("|").removeCharacters (" \n");
                for (const auto* old : { u8"回目", u8"PRESS" })
                    if (drawn.contains (juce::String::fromUTF8 (old))) fail ("old words drawn: " + log.texts().joinIntoString (" | "));
                if (state.preparing) std::cout << "CONFIRMNAME preparing " << button->getButtonText() << " | "
                                               << log.texts().joinIntoString (" | ") << std::endl;
                const auto help = button->getTooltip();
                const bool asking = juce::String (state.status) == "PRESS 3";
                const auto say = [] (const char* text) { return juce::String::fromUTF8 (text); };
                if (state.cut && ! state.preparing)
                {
                    // A list that stopped on its own names the button to continue with.
                    const auto named = japanese
                        ? help.fromFirstOccurrenceOf (say (u8"「"), false, false).upToFirstOccurrenceOf (say (u8"」"), false, false)
                        : help.fromFirstOccurrenceOf ("press ", false, false).upToLastOccurrenceOf (" once.", false, false);
                    if (help.contains (say (japanese ? u8"「" : "press ")) && named != button->getButtonText())
                        fail ("sentence names another button: " + named);
                }
                else if (help != MeasureLayout::confirmationHelp (true, japanese, asking))
                    fail ("help differs from the two-press sentence");
                const auto word = asking ? say (japanese ? u8"測定開始" : "Start measurement")
                    : state.continuing && ! state.signal ? say (japanese ? u8"続きから測定" : "Resume")
                    : say (japanese ? u8"確認 −60 dBFS" : u8"Check −60 dBFS");
                if (button->getButtonText() != word) fail ("button word differs: " + word);
                if (button->getDescription() != help && ! state.signal) fail ("screen reader differs");
                if (! state.signal && notice.isNotEmpty() && notice != help) fail ("notice differs: " + notice);
                if (state.cut && ! state.preparing)
                {
                    auto* save = dynamic_cast<observatory::Button*> (view->findChildWithID ("measure-save-result"));
                    if (button->findColour (juce::TextButton::textColourOffId) != juce::Colour { 0xffedcf96 }
                        || ! button->isColourSpecified (juce::TextButton::textColourOffId)) fail ("continue button is not gold");
                    if (button->isPrimary() || save == nullptr || ! save->isPrimary()) fail ("Save is not the only framed action");
                }
            }
    }
    return ok;
}
}
