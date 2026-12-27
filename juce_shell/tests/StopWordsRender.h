#pragma once
// The screens a first-time user meets when a stopped measurement stops, cannot start or
// reads only part: AUTO and SIGNAL with PRE connected, both languages, at 300% (900x600).
// KIRIN_STOPWORDS_PANELS writes the pictures.
#include "../src/HyphaLanguage.h"
#include "../src/HyphaObservatoryView.h"
#include "../src/HyphaTextStyle.h"
#include "../src/signal/ProductWaitCause.h"

namespace hypha::tests::stop_words
{
struct Screen { juce::String name, words; bool japanese; };

inline std::vector<Screen> render()
{
    using namespace measure_face;
    using Cause = signal_product::wait_cause::Cause;
    const auto output = juce::SystemStats::getEnvironmentVariable ("KIRIN_STOPWORDS_PANELS", {});
    std::vector<Screen> screens;
    for (const auto lang : { i18n::Language::english, i18n::Language::japanese })
    {
        const i18n::ScopedLanguage scoped (lang);
        const bool japanese = lang == i18n::Language::japanese;
        const auto shoot = [&] (const char* name, unsigned mode, bool ready, const juce::String& blocker,
                                const AutoSnapshot& automatic, const SignalSnapshot& signal)
        {
            const std::unique_ptr<observatory::View> heap (new observatory::View (observatory::Role::post));
            auto& view = *heap;
            view.onSignalRequest = [] (auto&&...) { return false; };
            view.onMeasureRequest = [] (auto&&...) { return false; };
            view.addToDesktop (juce::ComponentPeer::windowIsTemporary); // Start is offered only to a window on screen
            view.setSize (900, 600);
            view.setVisible (true);
            view.syncProductPanel (true);
            view.readProductSnapshots = [] (auto&, auto&) { return false; }; // as the product: a reader is bound
            view.setDomain (observatory::Domain::measure);
            view.restoreMeasureMode (mode);
            view.setMeasurePath (true, false, true); // PRE is connected, the DAW is stopped
            view.setAutoSnapshot (automatic);
            view.setSignalSnapshot (signal);
            if (automatic.fileToken != 0) view.setMeasureFilePresentation (automatic.fileToken);
            for (int i = 0; i < 13; ++i) // an offer has to have stood for a second before it can be pressed
            {
                juce::Thread::sleep (100);
                view.setSignalControls (71, ready, blocker);
            }
            view.resized();
            view.createComponentSnapshot (view.getLocalBounds());
            text_style::ShownTextLog log;
            const auto image = view.createComponentSnapshot (view.getLocalBounds());
            screens.push_back ({ name, log.texts().joinIntoString ("\n"), japanese });
            if (output.isEmpty()) return;
            const auto root = juce::File (output);
            root.createDirectory();
            juce::FileOutputStream stream (root.getChildFile (juce::String (name) + (japanese ? "-ja.png" : "-en.png")));
            if (stream.openedOk() && stream.setPosition (0) && stream.truncate().wasOk())
                juce::PNGImageFormat().writeImageToStream (image, stream);
        };
        const auto cut = [] (Cause cause, int measured)
        {
            AutoSnapshot a;
            a.run = 81; a.revision = 3; a.measured = measured; a.decided = measured ? 24 : 0;
            a.stage = SessionStage::stopped;
            a.status = "STOP";
            a.ended = true;
            a.endCause = static_cast<std::uint8_t> (cause);
            return a;
        };
        shoot ("1-auto-stopped-gap", 0, false, "BLOCKED CONTROL", cut (Cause::observingGap, 0), {});
        auto resumable = cut (Cause::observingGap, 9);
        resumable.resumable = resumable.continuing = true;
        resumable.status = juce::String::fromUTF8 (u8"PRESS 1 · −60 dBFS"); // a cut list asks for its first press again
        resumable.interruptedRun = 81;
        resumable.fileToken = 71;
        shoot ("2-auto-stopped-resume", 0, true, {}, resumable, {});
        auto next = AutoSnapshot {};
        next.run = 81; next.revision = 3; next.measured = next.decided = 6;
        next.stage = SessionStage::complete;
        next.status = "COMPLETE";
        shoot ("3-auto-next-blocked", 0, false, "BLOCKED CONTROL", next, {});
        auto thread = next;
        thread.measured = 5;
        thread.status = "PARTIAL 1  CPU STATE UNKNOWN THREAD";
        shoot ("4-auto-load-thread", 0, false, {}, thread, {});
        thread.status = "PARTIAL 3  CPU STATE UNKNOWN THREAD  HW UNCALIBRATED";
        thread.measured = 3;
        shoot ("5-auto-load-thread-more", 0, false, {}, thread, {});

        SignalSnapshot plan;
        plan.selection.origin = { 81, 1 };
        plan.selection.plan = 91;
        plan.selection.sampleRate = 48000;
        plan.selection.buffer = 256;
        plan.selection.repeats = 1;
        plan.selection.host = "UI fixture";
        plan.selection.format = "AU";
        plan.selection.family = "RESPONSE";
        plan.selection.locked = false;
        plan.selection.segments.push_back ({ Wave::sine, 1000.0, 1000.0, -18.0, 4800, 0, "L/R" });
        plan.plans.push_back (plan.selection);
        plan.status = juce::String::fromUTF8 (u8"PRESS 1 · -60 dBFS");
        plan.takeInterrupted = true;
        plan.endCause = static_cast<std::uint8_t> (Cause::observingGap); // after-only
        AutoSnapshot origin;
        origin.run = 81;
        shoot ("6-signal-stopped", 2, true, {}, origin, plan);
    }
    return screens;
}
}
