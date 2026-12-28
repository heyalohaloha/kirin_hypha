#pragma once
#include "../src/HyphaLanguage.h"
#include "../src/HyphaMeasurePainter.h"
#include "../src/HyphaObservatoryButton.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include <iostream>
#include <memory>

// A DAW that cannot report its device buffer: the reason says to choose it, AUTO's and SIGNAL's own
// button opens the choice, and both go back once it is chosen or cannot be offered.
namespace hypha::tests
{
// Written only when KIRIN_DAWNAME_PICTURES names a folder.
inline void longGuidance (juce::Component& view, const char* name, i18n::Language lang, int width)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable ("KIRIN_DAWNAME_PICTURES", {});
    if (folder.isEmpty() || juce::String (name) != "Studio Pro") return;
    const auto file = juce::File (folder).getChildFile (juce::String (lang == i18n::Language::japanese ? "long-ja-" : "long-en-")
        + juce::String (width) + ".png");
    file.deleteFile();
    if (auto stream = file.createOutputStream())
        juce::PNGImageFormat().writeImageToStream (view.createComponentSnapshot (view.getLocalBounds()), *stream);
}
inline bool verifyDeviceBufferPrompt()
{
    using namespace measure_face;
    using Host = juce::PluginHostType;
    struct Daw { const char* name; const char* code; const char* setting; const char* japanese; Host::HostType host = Host::UnknownHost; };
    // The Japanese screen says the DAW's own Japanese name, with the English one, where its maker publishes one.
    constexpr Daw daws[] {
        { "Cubase Mac", "BLOCKED CUBASE DEVICE BUFFER", "Studio Setup", u8"スタジオ設定" },
        { "Cubase Win", "BLOCKED CUBASE GEOMETRY ONLY", "Studio Setup", u8"スタジオ設定" },
        { "Sonar", "BLOCKED SONAR DEVICE BUFFER", "Driver Settings", u8"デバイスの設定" },
        { "Studio Pro", "BLOCKED STUDIO PRO DEVICE BUFFER", "Audio Setup", u8"オーディオ設定" },
        { "Pro Tools Win", "BLOCKED AAX PLAYBACK ENGINE", "Playback Engine", u8"プレイバックエンジン" },
        { "Live Win", "BLOCKED BUFFER SOURCE", "Audio", u8"環境設定", Host::AbletonLiveGeneric },
        { "Bitwig Mac", "BLOCKED BUFFER", "Block size", u8"Block size", Host::BitwigStudio },
        { "Logic", "BLOCKED BUFFER", "I/O Buffer Size", u8"オーディオ", Host::AppleLogic },
        { "REAPER Win", "BLOCKED BUFFER SOURCE", "Preferences > Audio > Device", u8"Preferences > Audio > Device", Host::Reaper },
        { "other DAW", "BLOCKED BUFFER", "DAW", u8"DAW" } };
    constexpr int sizes[][2] { {300,200}, {600,400}, {900,600}, {1200,800} };
    const auto pictures = juce::SystemStats::getEnvironmentVariable ("KIRIN_AUTOFACE_PICTURES", {});
    enum class Screen { autoFace, signalNoPlan, signalPlan };
    bool ok = true;
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage current (lang);
        for (const auto& size : sizes)
            for (const auto& daw : daws)
                for (const auto screen : { Screen::autoFace, Screen::signalNoPlan, Screen::signalPlan })
                {
                    deviceBufferHost() = daw.host;
                    const auto view = std::make_unique<observatory::View> (observatory::Role::post);
                    view->setVisible (true);
                    view->setSize (size[0], size[1]);
                    view->setDomain (observatory::Domain::measure);
                    view->restoreMeasureMode (screen == Screen::autoFace ? 0 : 2);
                    view->setMeasurePath (true, false, true);
                    view->onSignalRequest = [] (bool, auto, auto) {};
                    view->onMeasureRequest = [] (const auto&) { return false; };
                    bool unchosen = false;
                    juce::Component* opened = nullptr;
                    view->deviceBufferUnchosen = [&unchosen] { return unchosen; };
                    view->onChooseDeviceBuffer = [&opened] (juce::Component& anchor) { opened = &anchor; };
                    if (screen == Screen::signalPlan)
                    {
                        AutoSnapshot held; held.run = 81;
                        view->setAutoSnapshot (held);
                        SignalSnapshot plan;
                        plan.selection.origin = { 81, 1 }; plan.selection.plan = 91; plan.selection.sampleRate = 48000;
                        plan.selection.buffer = 256; plan.selection.repeats = 1; plan.selection.host = "UI fixture";
                        plan.selection.format = "VST3"; plan.selection.family = "RESPONSE";
                        plan.selection.segments.push_back ({ Wave::sine, 1000.0, 1000.0, -18.0, 4800, 0, "L/R" });
                        plan.plans.push_back (plan.selection);
                        view->setSignalSnapshot (plan);
                    }
                    const auto* id = screen == Screen::autoFace ? "measure-auto-run"
                        : screen == Screen::signalNoPlan ? "measure-signal-start" : "measure-repeat";
                    juce::StringArray texts;
                    const auto draw = [&] {
                        text_style::ShownTextLog log;
                        view->createComponentSnapshot (view->getLocalBounds());
                        texts = log.texts();
                    };
                    const auto fail = [&] (const juce::String& what) {
                        std::cerr << "buffer prompt " << what << " : " << daw.name << " screen " << int (screen)
                                  << " at " << size[0] << (lang == i18n::Language::english ? " en : " : " ja : ")
                                  << texts.joinIntoString (" | ") << '\n';
                        ok = false;
                    };
                    const auto label = i18n::tr (chooseDeviceBufferLabel);
                    const auto reason = i18n::tr (chooseDeviceBufferReason (daw.code));
                    // The first line names the DAW's own setting.
                    const auto first = reason.upToFirstOccurrenceOf ("\n", false, false);
                    const auto japanese = juce::String::fromUTF8 (reinterpret_cast<const char*> (daw.japanese));
                    if (lang == i18n::Language::english ? ! first.contains (daw.setting)
                                                        : ! first.contains (japanese)) { std::cerr << "buffer prompt names " << daw.name << " : " << first << '\n'; ok = false; }
                    const auto button = [&] {
                        return dynamic_cast<observatory::Button*> (view->findChildWithID (id));
                    };
                    const auto press = [&] {
                        opened = nullptr;
                        if (auto* b = button(); b != nullptr && b->onClick) b->onClick();
                    };
                    const auto asks = [&] (const char* when) {
                        draw();
                        auto* b = button();
                        if (b == nullptr || ! b->isVisible()) { fail (juce::String (when) + " no button"); return; }
                        if (b->getButtonText() != label || ! b->isEnabled() || ! b->isPrimary())
                            fail (juce::String (when) + " button does not ask: " + b->getButtonText());
                        const auto help = chooseDeviceBufferHelp (daw.code, [] (const char* text) { return i18n::tr (text); });
                        const auto safety = i18n::tr (juce::String (daw.code) == "BLOCKED AAX PLAYBACK ENGINE"
                            ? "Close the window and leave playback stopped." : "Keep playback stopped");
                        if (b->getTooltip() != help || b->getDescription() != help || !help.startsWith (reason)
                            || !help.contains (i18n::tr (chooseDeviceBufferFact (daw.code)))
                            || !help.contains (safety)
                            || help.fromFirstOccurrenceOf (reason, false, false).contains (reason)
                            || help.contains (i18n::tr (MeasureLayout::blockText (daw.code))))
                            fail (juce::String (when) + " one next action, safety and reason facts");
                        if (! texts.contains (label)) fail (juce::String (when) + " button word cut");
                        const auto drawn = texts.joinIntoString ("").removeCharacters (" \n");
                        if (size[0] >= 900 && ! drawn.contains (first.removeCharacters (" ")))
                            fail (juce::String (when) + " the setting's name is not drawn whole");
                        for (const auto& text : texts)
                            if (text.endsWith (juce::String::charToString (0x2026))) { fail ("cut " + text); break; }
                        // Two lines: each half of the reason is drawn as one line, never wrapped again.
                        if (screen == Screen::autoFace && size[0] >= 900)
                            for (const auto& line : juce::StringArray::fromLines (reason))
                                if (! texts.contains (line)) fail (juce::String (when) + " the reason takes a third line: " + line);
                        // AUTO: the whole word is seen, and QUICK and FULL stand clear of it.
                        if (screen == Screen::autoFace && size[0] >= 600)
                        {
                            const int needed = signalButtonWidth (view->presentationContext(), label, 0);
                            if (b->getWidth() < needed)
                                fail (juce::String (when) + " AUTO button word has no room: " + juce::String (b->getWidth()) + " < " + juce::String (needed));
                            for (auto* other : view->getChildren())
                                if (other != b && other->isVisible() && other->getComponentID().startsWith ("measure-auto-")
                                    && other->getBounds().intersects (b->getBounds()))
                                    fail (juce::String (when) + " AUTO button meets " + other->getComponentID());
                        }
                        // SIGNAL: the button has room for its whole word, nothing else is offered in that
                        // place, and the text beside it says where to read the buffer.
                        if (screen == Screen::signalNoPlan)
                        {
                            // At 300 px the tabs leave less; MEASURE opens at 900 px, and the word itself is checked above.
                            const int needed = signalButtonWidth (view->presentationContext(), label, 0);
                            if (size[0] >= 600 && b->getWidth() < needed)
                                fail (juce::String (when) + " button word has no room: " + juce::String (b->getWidth()) + " < " + juce::String (needed));
                            for (auto* other : view->getChildren())
                                if (other != b && other->isVisible() && other->getComponentID().startsWith ("measure-")
                                    && other->getBounds().intersects (b->getBounds()))
                                    fail (juce::String (when) + " covered by " + other->getComponentID());
                            if (auto* plan = view->findChildWithID ("measure-plan"); plan != nullptr && plan->isVisible())
                                fail (juce::String (when) + " offers a plan before the buffer");
                        }
                        press();
                        if (opened != b) fail (juce::String (when) + " press does not open the choice");
                    };
                    const auto quiet = [&] (const char* when) {
                        draw();
                        auto* b = button();
                        if (b != nullptr && b->getButtonText() == label) fail (juce::String (when) + " still asks");
                        if (texts.contains (label) || texts.joinIntoString (" ").contains (reason))
                            fail (juce::String (when) + " offers a choice that is not there");
                        press();
                        if (opened != nullptr) fail (juce::String (when) + " opens a choice");
                    };
                    const auto picture = [&] (const char* name) {
                        if (pictures.isEmpty() || screen != Screen::autoFace || size[0] < 900
                            || lang != i18n::Language::japanese || juce::String (daw.name) != "Cubase Mac") return;
                        const juce::File file = juce::File (pictures).getChildFile (juce::String (name) + "-ja-"
                            + juce::String (size[0]) + ".png");
                        file.getParentDirectory().createDirectory();
                        file.deleteFile();
                        juce::FileOutputStream stream (file);
                        if (stream.openedOk())
                            juce::PNGImageFormat().writeImageToStream (
                                view->createComponentSnapshot (view->getLocalBounds(), true, 2.0f), stream);
                    };
                    view->setSignalControls (71, false, daw.code);
                    view->setMeasureStatusCaption (i18n::tr (MeasureLayout::blockText (daw.code)));
                    quiet ("unavailable");
                    picture ("buffer-before");
                    unchosen = true;
                    view->setSignalControls (71, false, "BLOCKED PAIR"); // another reason, then the buffer again
                    view->setSignalControls (71, false, daw.code);
                    view->setMeasureStatusCaption (i18n::tr (MeasureLayout::blockText (daw.code)));
                    asks ("unchosen");
                    picture ("buffer-after");
                    // Each DAW's screen, written only when KIRIN_DAWNAME_PICTURES names a folder.
                    if (const auto folder = juce::SystemStats::getEnvironmentVariable ("KIRIN_DAWNAME_PICTURES", {});
                        folder.isNotEmpty() && screen == Screen::autoFace && size[0] >= 900)
                    {
                        const auto file = juce::File (folder).getChildFile (juce::String (daw.name).removeCharacters (" ")
                            + (lang == i18n::Language::japanese ? "-ja-" : "-en-") + juce::String (size[0]) + ".png");
                        file.getParentDirectory().createDirectory();
                        file.deleteFile();
                        if (auto stream = file.createOutputStream())
                            juce::PNGImageFormat().writeImageToStream (view->createComponentSnapshot (view->getLocalBounds()), *stream);
                    }
                    // A guidance longer than two lines leaves the result column its cards and dashes.
                    if (screen == Screen::autoFace && size[0] >= 900)
                    {
                        view->setMeasureStatusCaption (i18n::tr (MeasureLayout::blockText ("BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY"))
                            + "\n" + i18n::tr (MeasureLayout::blockText (daw.code)));
                        view->setSignalControls (71, false, "BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY");
                        unchosen = false;
                        view->setSignalControls (71, false, "BLOCKED PAIR");
                        view->setSignalControls (71, false, "BLOCKED STUDIO PRO DEVICE BUFFER HAL ONLY");
                        draw();
                        const auto dashes = std::count (texts.begin(), texts.end(), juce::String::charToString (0x2014));
                        if (dashes < 6) fail ("long guidance drops the dashes: " + juce::String (int (dashes)));
                        longGuidance (*view, daw.name, lang, size[0]);
                    }
                    unchosen = false;
                    view->setSignalControls (71, true);
                    view->setMeasureStatusCaption ({});
                    quiet ("chosen");
                }
    }
    deviceBufferHost() = Host::UnknownHost;
    // REAPER and Logic read the device buffer themselves: they are never asked to choose it.
    for (const auto* code : { "BLOCKED REAPER DEVICE BUFFER", "BLOCKED REAPER AU DEVICE SOURCE", "BLOCKED AU LOGIC BUFFER" })
        if (deviceBufferBlock (code)) { std::cerr << "buffer prompt asks " << code << '\n'; ok = false; }
    return ok;
}
}
