#pragma once
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryButton.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include "../src/HyphaTheme.h"
#include "../src/measure/StepWords.h"
#include "MeasureAutoFaceSizesContract.h"
#include <cmath>
#include <iostream>
#include <memory>

// A button that can be pressed and one that cannot are told apart by the brightness of the word
// (at least 1.6 to 1), and SIGNAL asks for its press the way AUTO does: one gold button, named by
// one large sentence.
namespace hypha::tests
{
namespace button_states
{
inline double linear (double v) { return v <= 0.04045 ? v / 12.92 : std::pow ((v + 0.055) / 1.055, 2.4); }
inline double luminance (juce::Colour c)
{
    return 0.2126 * linear (c.getFloatRed()) + 0.7152 * linear (c.getFloatGreen()) + 0.0722 * linear (c.getFloatBlue());
}
// The brightest pixel inside the button's edge, over the panel's colour.
inline double brightest (juce::Button& button)
{
    const auto image = button.createComponentSnapshot (button.getLocalBounds().reduced (4, 3), false, 2.0f);
    double best = 0.0;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
            best = juce::jmax (best, luminance (BG.overlaidWith (image.getPixelAt (x, y))));
    return best;
}
inline double ratio (juce::Button& button)
{
    const bool was = button.isEnabled();
    button.setEnabled (true);
    const auto on = brightest (button);
    button.setEnabled (false);
    const auto off = brightest (button);
    button.setEnabled (was);
    return (on + 0.05) / (off + 0.05);
}
inline void collect (juce::Component& parent, std::vector<juce::Button*>& out)
{
    for (auto* child : parent.getChildren())
    {
        if (! child->isVisible()) continue;
        if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr && button->getWidth() > 0)
            out.push_back (button);
        collect (*child, out);
    }
}
}
inline bool verifyMeasureButtonStates()
{
    using namespace measure_face;
    enum class Page { autoFace, sound, signalNoPlan, signalAsks, signalSecond, signalRuns, signalQuiet };
    constexpr Page pages[] { Page::autoFace, Page::sound, Page::signalNoPlan, Page::signalAsks, Page::signalSecond, Page::signalRuns, Page::signalQuiet };
    constexpr int sizes[][2] { {300,200}, {600,400}, {900,600}, {1200,800} };
    const auto pictures = juce::SystemStats::getEnvironmentVariable ("KIRIN_SIGNALBTN_PICTURES", {});
    bool ok = true;
    int measured = 0;
    double lowest = 100.0;
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage current (lang);
        const bool japanese = lang == i18n::Language::japanese;
        for (const auto role : { observatory::Role::pre, observatory::Role::post })
        for (const auto& size : sizes)
        for (const auto page : pages)
        {
            if (role == observatory::Role::pre && page != Page::autoFace) continue;
            const auto view = std::make_unique<observatory::View> (role);
            view->addToDesktop (juce::ComponentPeer::windowIsTemporary);
            view->setVisible (true);
            view->setSize (size[0], size[1]);
            view->setDomain (observatory::Domain::measure);
            view->restoreMeasureMode (page == Page::autoFace ? 0 : page == Page::sound ? 1 : 2);
            view->setMeasurePath (true, false, true);
            view->onSignalRequest = [] (bool, auto, auto) {};
            view->onMeasureRequest = [] (const auto&) { return false; };
            view->onMeasureSaveFile = [] (auto) {};
            view->onActionNotice = [] (const juce::String&) {};
            view->syncProductPanel (true);
            view->readProductSnapshots = [] (auto&, auto&) { return false; };
            view->setSignalControls (71, true);
            const bool signal = page == Page::signalAsks || page == Page::signalSecond || page == Page::signalRuns || page == Page::signalQuiet;
            if (signal)
            {
                AutoSnapshot held; held.run = 81;
                // A running SIGNAL measurement: the product puts the stage on this snapshot.
                if (page == Page::signalRuns || page == Page::signalQuiet) held.stage = SessionStage::measuring;
                view->setAutoSnapshot (held);
                SignalSnapshot plan;
                plan.status = page == Page::signalAsks ? juce::String::fromUTF8 (u8"PRESS 1 · −60 dBFS")
                            : page == Page::signalSecond ? juce::String::fromUTF8 (u8"PRESS 3 · −20 dBFS")
                            : page == Page::signalRuns ? juce::String::fromUTF8 (u8"POST MUTE 3 · −20 dBFS")
                            : juce::String::fromUTF8 (u8"POST MUTE 1 · −60 dBFS");
                plan.selection.origin = { 81, 1 }; plan.selection.plan = 91; plan.selection.sampleRate = 48000;
                plan.selection.buffer = 256; plan.selection.repeats = 1; plan.selection.host = "UI fixture";
                plan.selection.format = "VST3"; plan.selection.family = "RESPONSE";
                plan.selection.segments.push_back ({ Wave::sine, 1000.0, 1000.0, -18.0, 4800, 0, "L/R" });
                plan.plans.push_back (plan.selection);
                view->setSignalSnapshot (plan);
            }
            for (int i = 0; i < 13 && size[0] >= 600; ++i) { juce::Thread::sleep (100); view->setSignalControls (71, true); }
            const char* name = page == Page::autoFace ? "auto" : page == Page::sound ? "sound"
                             : page == Page::signalNoPlan ? "signal-noplan" : page == Page::signalAsks ? "signal-press1"
                             : page == Page::signalSecond ? "signal-press2"
                             : page == Page::signalQuiet ? "signal-quiet" : "signal-runs";
            const auto fail = [&] (const juce::String& what) {
                std::cout << "BUTTONSTATE " << (japanese ? "ja " : "en ") << (role == observatory::Role::post ? "POST " : "PRE ")
                          << size[0] << " " << name << " " << what << std::endl;
                ok = false;
            };
            std::vector<juce::Button*> buttons;
            button_states::collect (*view, buttons);
            for (auto* button : buttons)
            {
                auto* own = dynamic_cast<observatory::Button*> (button);
                if (button->getToggleState() || button->getButtonText().isEmpty() || button->getButtonText() == "Hypha information" // a drawn mark, no word
                    || (own != nullptr && (own->isStatusOnly() || own->drawsOwnShape()))) continue;
                const auto r = button_states::ratio (*button);
                ++measured;
                lowest = juce::jmin (lowest, r);
                if (r < 1.6) fail (button->getButtonText() + " pressable and not differ only " + juce::String (r, 2));
            }
            if (! pictures.isEmpty() && role == observatory::Role::post && size[0] >= 900
                && (page == Page::signalAsks || page == Page::signalSecond || page == Page::signalRuns || page == Page::signalQuiet))
            {
                const juce::File file = juce::File (pictures).getChildFile (juce::String (name) + (japanese ? "-ja-" : "-en-")
                    + juce::String (size[0]) + ".png");
                file.getParentDirectory().createDirectory();
                file.deleteFile();
                if (auto stream = file.createOutputStream())
                    juce::PNGImageFormat().writeImageToStream (view->createComponentSnapshot (view->getLocalBounds()), *stream);
            }
            if (page == Page::signalRuns) // the stage's level is written with the one minus the screen uses
            {
                text_style::ShownTextLog ink;
                view->createComponentSnapshot (view->getLocalBounds());
                for (const auto& text : ink.texts())
                    if (text.contains ("-60")) fail ("ASCII minus on the screen: " + text);
            }
            // While a measurement runs, Stop is the button that stands out, as on AUTO's page.
            if ((page == Page::signalRuns || page == Page::signalQuiet) && size[0] >= 600)
                for (auto* button : buttons)
                {
                    auto* own = dynamic_cast<observatory::Button*> (button);
                    if (own == nullptr) continue;
                    if (own->isPrimary() && own->isEnabled()) fail ("gold while running: " + own->getButtonText());
                    if (own->getButtonText() == "Stop" && (! own->isEnabled()
                            || own->findColour (juce::TextButton::textColourOffId) != juce::Colour { 0xffedcf96 }))
                        fail ("Stop does not stand out");
                }
            if (signal)
            {
                // The product's step words never reach the screen, and at 300% and above the
                // sentence that replaces them is whole.
                text_style::ShownTextLog shown;
                view->createComponentSnapshot (view->getLocalBounds());
                const auto all = shown.texts().joinIntoString ("").removeCharacters (" \n");
                for (const auto* word : { u8"PRESS1", u8"PRESS2", u8"PRESSBODY", u8"POSTMUTE", u8"押す1", u8"押す2", u8"押すBODY", u8"POST消音" })
                    if (all.contains (juce::String::fromUTF8 (reinterpret_cast<const char*> (word))))
                        fail ("product word on screen: " + shown.texts().joinIntoString (" | "));
                if ((page == Page::signalRuns || page == Page::signalQuiet) && size[0] >= 900)
                {
                    const auto sentence = stepSentence (juce::String::fromUTF8 (
                        page == Page::signalRuns ? u8"POST MUTE 3 · −20 dBFS" : u8"POST MUTE 1 · −60 dBFS"));
                    if (! all.contains (sentence.removeCharacters (" ")))
                        fail ("running sentence not whole: " + sentence + " / " + shown.texts().joinIntoString (" | "));
                }
            }
            if (page != Page::signalAsks && page != Page::signalSecond) continue;
            int gold = 0;
            juce::String goldWord;
            for (auto* button : buttons)
                if (auto* own = dynamic_cast<observatory::Button*> (button); own != nullptr && own->isPrimary() && own->isEnabled())
                { ++gold; goldWord = own->getButtonText(); }
            text_style::ShownTextLog log;
            view->createComponentSnapshot (view->getLocalBounds());
            const auto drawn = log.texts().joinIntoString ("").removeCharacters (" \n");
            if (size[0] >= 600)
            {
                if (gold != 1) fail ("gold buttons " + juce::String (gold) + " " + goldWord);
                const auto sentence = MeasureLayout::confirmationHelp (true, japanese, page == Page::signalSecond);
                if (! drawn.contains (sentence.removeCharacters (" ")))
                    fail ("sentence not drawn: " + sentence + " / " + log.texts().joinIntoString (" | "));
            }
        }
    }
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage current (lang);
        const bool japanese = lang == i18n::Language::japanese;
        const auto press = stepSentence (juce::String::fromUTF8 (u8"PRESS / LEAK 3 · −20 dBFS"));
        const auto quiet = stepSentence (juce::String::fromUTF8 (u8"CHECKING 2 · −40 dBFS"));
        const auto loud = stepSentence (juce::String::fromUTF8 (u8"POST MUTE 4 · −14 dBFS"));
        std::cout << "BUTTONSTATE words " << press << " | " << quiet << " | " << loud << std::endl;
        if (press != MeasureLayout::confirmationHelp (true, japanese, true) + " / LEAK"
            || ! quiet.contains (juce::String::fromUTF8 (japanese ? u8"小さな音" : "quiet sounds"))
            || loud.contains ("dBFS") || loud.contains (juce::String::fromUTF8 (u8"回目"))
            || stepSentence ("STANDBY").isNotEmpty()) ok = false;
    }
    std::cout << "BUTTONSTATE measured " << measured << " lowest " << juce::String (lowest, 2) << std::endl;
    return ok && measured > 0;
}
}
