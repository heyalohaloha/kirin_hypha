#pragma once
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include <iostream>
#include <memory>

// N1725: while AUTO measures, the other page buttons and the result cards do not switch.
// View only: that the processor keeps measuring is not checked here.
namespace hypha::tests
{
inline bool verifyMeasureBusySwitch()
{
    using namespace measure_face;
    const auto pictures = juce::SystemStats::getEnvironmentVariable ("KIRIN_N1725_PICTURES", {});
    bool ok = true;
    const auto expect = [&] (bool value, const char* what) {
        if (! value) { std::cout << "BUSYSWITCH " << what << std::endl; ok = false; }
    };
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage current (lang);
        const auto view = std::make_unique<observatory::View> (observatory::Role::post);
        view->addToDesktop (juce::ComponentPeer::windowIsTemporary);
        view->setVisible (true);
        view->setSize (900, 600);
        view->setDomain (observatory::Domain::measure);
        view->restoreMeasureMode (0);
        view->setMeasurePath (true, false, true);
        int notices = 0, changes = 0, stops = 0;
        juce::String last;
        view->onActionNotice = [&] (const juce::String& text) { ++notices; last = text; view->setFeedback (text); };
        view->onMeasureModeChanged = [&] (std::uint8_t) { ++changes; };
        view->onSignalRequest = [&] (bool start, auto, auto) { if (! start) ++stops; };
        view->onMeasureRequest = [] (const auto&) { return false; };
        view->syncProductPanel (true);
        view->readProductSnapshots = [] (auto&, auto&) { return false; };
        view->setSignalControls (71, false);

        AutoSnapshot held; held.run = 1; held.revision = 1; held.stage = SessionStage::measuring;
        ObservedPoint p;
        auto& s = p.selection;
        s.origin = { 1, 1 }; s.plan = 1; s.sampleRate = 48000; s.buffer = 512; s.repeats = 3; s.family = "LEVEL x FREQ";
        s.segments = { { Wave::silence, 0., 0., -60., 4800, 0, "L/R" }, { Wave::sine, 1000., 1000., -18., 24000, 1, "L/R" },
                       { Wave::silence, 0., 0., -60., 14400, 0, "L/R" } };
        s.focus = 1; p.measured = p.coherent = true; p.delta = 0.5;
        // The six summary slots are fixed, DELAY first: the row under the first card
        // and under the keyboard cursor is the DELAY one.
        held.rows.push_back ({ "DELAY", "0.50 ms", {}, s.origin, {} });
        held.points.push_back (std::move (p));
        held.measured = held.decided = 1;
        view->setAutoSnapshot (held);

        juce::Button* autoTab = nullptr; juce::Button* sound = nullptr; juce::Button* signal = nullptr;
        for (auto* child : view->getChildren())
            if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr && button->getRadioGroupId() == 24016)
            {
                if (button->getButtonText() == "AUTO") autoTab = button;
                else if (button->getButtonText() == "SOUND") sound = button;
                else if (button->getButtonText() == "SIGNAL") signal = button;
            }
        expect (autoTab && sound && signal, "page buttons not found");
        if (! autoTab || ! sound || ! signal) return false;
        const auto press = [] (juce::Button* button) {
            button->setToggleState (true, juce::dontSendNotification);
            button->onClick();
        };
        const auto* message = lang == i18n::Language::japanese
            ? u8"測定中です。切り替えるには先に「停止」を押します。"
            : u8"Measuring. Press Stop first to switch.";

        // 1. The other pages.
        for (auto* button : { sound, signal })
        {
            const int before = notices;
            press (button);
            expect (notices == before + 1 && changes == 0, "page switched or no notice while measuring");
            expect (autoTab->getToggleState() && ! button->getToggleState(), "selected mark moved");
        }
        expect (last == juce::String::fromUTF8 (reinterpret_cast<const char*> (message)), "notice words");
        if (! pictures.isEmpty())
        {
            const auto file = juce::File (pictures).getChildFile (juce::String ("measure-busy-notice-")
                + (lang == i18n::Language::japanese ? "ja" : "en") + "-900.png");
            file.getParentDirectory().createDirectory();
            file.deleteFile();
            if (auto stream = file.createOutputStream())
                juce::PNGImageFormat().writeImageToStream (view->createComponentSnapshot (view->getLocalBounds()), *stream);
        }

        // 2. A result card: direct, Return, screen reader press, mouse.
        auto* cards = view->findChildWithID ("measure-auto-inventory");
        expect (cards != nullptr && cards->isVisible(), "result cards not shown");
        if (cards == nullptr) return false;
        const auto byMouse = [&] {
            const auto layout = MeasureLayout (cards->getBounds()).inventory (6);
            const auto at = (layout.row (0, 6).getCentre() - cards->getPosition()).toFloat();
            const auto now = juce::Time::getCurrentTime();
            const juce::MouseEvent event (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier,
                1.0f, 0.0f, 0.0f, 0.0f, 0.0f, cards, cards, now, at, now, 1, false);
            cards->mouseDown (event);
            cards->mouseUp (event);
        };
        const auto byReturn = [&] { cards->keyPressed (juce::KeyPress (juce::KeyPress::returnKey)); };
        const auto byReader = [&] {
            if (auto* handler = cards->getAccessibilityHandler())
                handler->getActions().invoke (juce::AccessibilityActionType::press);
        };
        const std::function<void()> ways[] { byMouse, byReturn, byReader };
        for (const auto& way : ways)
        {
            const int before = notices;
            way();
            expect (notices == before + 1 && changes == 0 && ! view->measureResponsePresented(), "card opened or no notice while measuring");
            expect (autoTab->getToggleState(), "selected mark moved by card");
        }

        // 4. The other faces and back.
        for (const auto domain : { observatory::Domain::level, observatory::Domain::time,
                                   observatory::Domain::frequency, observatory::Domain::space })
        {
            view->setDomain (domain);
            view->setDomain (observatory::Domain::measure);
        }
        auto* stop = view->findChildWithID ("measure-auto-stop");
        expect (stop != nullptr && stop->isVisible() && stops == 0 && changes == 0 && autoTab->getToggleState(),
                "measurement view not kept after other faces");

        // 3. Before the run starts (confirmation) and after it ends, switching works as before.
        for (const bool asking : { true, false })
        {
            view->restoreMeasureMode (0);
            auto next = held; ++next.revision;
            next.stage = asking ? SessionStage::preparing : SessionStage::complete;
            if (asking) next.status = juce::String::fromUTF8 (u8"PRESS 1 · −60 dBFS");
            view->setAutoSnapshot (next);
            const int before = notices, changed = changes;
            press (sound);
            expect (notices == before && changes == changed + 1 && sound->getToggleState(), "page did not switch when idle");
        }
        view->restoreMeasureMode (0);
        auto done = held; done.revision += 2; done.stage = SessionStage::complete;
        view->setAutoSnapshot (done);
        const int before = notices;
        byMouse();
        expect (notices == before && view->measureResponsePresented(), "card did not open after the run");
    }
    return ok;
}
}
