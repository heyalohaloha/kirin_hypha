#pragma once
// A cut AUTO list on the product's own screen: the audio device starts again, "Resume" is offered,
// two presses continue it, three times over with a prepare of the same format and once without one.
// Then another block size, sample rate and channel count each drop the list.
// A real Mac did this 10 times in 27 minutes, each gap 0.1 to 0.35 s. Real PRE and POST
// processors, the real view and its button; only the host is the stopped REAPER of the chain.
#include "StopReasonTakeProductTest.h"
#include "../src/HyphaObservatoryView.h"

namespace hypha::tests::continuation_after_restart
{
struct Screen
{
    stop_reason_take::Chain chain;
    observatory::View view { observatory::Role::post };
    int ticks = 0;
    Screen()
    {
        auto& post = *chain.post.processor;
        post.setMeasureModePreference (0);
        view.setBounds (0, 0, 900, 600);
        view.addToDesktop (juce::ComponentPeer::windowIsTemporary); // Start is offered only to a window on screen
        view.setVisible (true);
        view.setDomain (observatory::Domain::measure);
        view.restoreMeasureMode (0);
        view.readProductSnapshots = [&post] (auto& a, auto& s) { return post.readProductSnapshots (a, s); };
        view.onPlanChange = [&post] (const auto& plan) { post.prepareProductPlan (plan); };
        view.onMeasureRequest = [&post] (const auto& r) { return post.requestProductMeasurement (r); };
        view.onSignalRequest = [] (bool, std::uint64_t, std::uint64_t) {}; // the AUTO button stays off without it
        view.onAutoContinuationChosen = [&post] (bool resume) { post.setAutoContinuation (resume); };
    }
    // One block, and every eighth block what the editor's AUTO face does on its timer.
    void block (bool audio = true)
    {
        auto& post = *chain.post.processor;
        if (audio) chain.block();
        if (++ticks % 8 != 0) return;
        view.restoreAutoPlan (post.autoPlanPreference());
        view.syncProductPanel (true);
        const bool ready = post.signalUserCanStart();
        view.setSignalControls (post.signalUserGeneration(), ready, {}, false, post.signalUserActionId());
        view.setMeasurePath (post.heartbeatLive(), post.isPlaying(), post.pairStatus() == KIRIN_PAIR_STATUS_PAIRED);
    }
    juce::TextButton& button()
    {
        auto* found = dynamic_cast<juce::TextButton*> (view.findChildWithID ("measure-auto-run"));
        if (found == nullptr) { std::cerr << "continuation: no AUTO button" << std::endl; std::exit (1); }
        return *found;
    }
    const measure_face::AutoSnapshot& list() const { return chain.automatic; }
    juce::String state()
    {
        return "button=\"" + button().getButtonText() + "\" enabled=" + juce::String (int (button().isEnabled()))
            + " status=" + list().status + " measured=" + juce::String ((int) list().measured)
            + " last=" + juce::String ((int) list().lastOrdinal) + " resumable=" + juce::String (int (list().resumable))
            + " continuing=" + juce::String (int (list().continuing)) + " why=" + juce::String (chain.post.reason())
            + " gen=" + juce::String ((juce::int64) chain.post.processor->signalUserGeneration())
            + " canStart=" + juce::String (int (chain.post.processor->signalUserCanStart()))
            + " shown=" + juce::String (int (view.autoPresented())) + " visible=" + juce::String (int (button().isVisible()));
    }
    template <class Done> bool until (double seconds, Done done)
    {
        for (int i = 0; i < static_cast<int> (seconds * 94); ++i)
        {
            block();
            if (done()) return true;
        }
        return false;
    }
    // Presses every offer that stays for 1.5 s until the list holds `target` items.
    // waitAtQuestion holds the second offer longer than the 10 s the continue choice is kept.
    int pressUntilMeasured (int target, double seconds, bool waitAtQuestion, juce::StringArray& labels)
    {
        std::uint64_t seen = 0;
        int held = 0, presses = 0;
        for (int i = 0; i < static_cast<int> (seconds * 94) && static_cast<int> (list().measured) < target; ++i)
        {
            block();
            if (i % 940 == 0) std::cout << "continuation:   waiting : " << state() << std::endl;
            auto& post = *chain.post.processor;
            const auto offer = post.signalUserCanStart() && button().isEnabled() && button().isVisible()
                ? post.signalUserGeneration() : 0;
            held = offer != 0 && offer == seen ? held + 1 : 0;
            seen = offer;
            const int wanted = waitAtQuestion && presses == 1 ? 94 * 13 : 141;
            if (held < wanted) continue;
            labels.add (button().getButtonText());
            std::cout << "continuation:   press " << presses + 1 << " : " << state() << std::endl;
            button().onClick();
            ++presses;
            held = 0, seen = 0;
            if (presses > 12) break;
        }
        return presses;
    }
    // The audio device stops for `milliseconds` while the window goes on, with or without prepare.
    void restartDevice (int milliseconds, bool prepare)
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds (milliseconds);
        chain.clock.advance (std::chrono::milliseconds (milliseconds));
        std::this_thread::sleep_until (end);
        if (prepare)
            for (auto* rig : { &chain.pre, &chain.post })
            {
                rig->processor->releaseResources();
                prepareFixtureProcessor (*rig->processor, 48000, 512);
            }
        chain.due = std::chrono::steady_clock::now();
    }
};

inline bool run()
{
    const host_identity::MeasureIdentity daw { host_identity::currentForMeasure (false).osBuild,
        host_identity::currentForMeasure (false).processArchitecture, "REAPER", "7.71" };
    const juce::ScopedValueSetter<const host_identity::MeasureIdentity*> standIn (host_identity::measureIdentityForTest, &daw);
    auto screen = std::make_unique<Screen>();
    auto& chain = screen->chain;
    chain.pre.api.answersDevice = chain.post.api.answersDevice = true;
    chain.pre.api.answersTrack = chain.post.api.answersTrack = true;
    chain.post.api.parent = chain.pre.api.parent;
    const auto fail = [&] (const char* what) { std::cerr << "continuation: " << what << " : " << screen->state() << std::endl; return false; };
    if (! screen->until (20, [&] { return fixtureStorageReady (*chain.pre.processor) && fixtureStorageReady (*chain.post.processor); }))
        return fail ("storage not ready");
    if (! screen->until (20, [&] { return chain.post.processor->setPairCandidate (chain.pre.processor->instanceId(), {}); }))
        return fail ("the pair was not accepted");

    juce::StringArray labels;
    int presses = screen->pressUntilMeasured (3, 120, false, labels);
    std::cout << "continuation: first run, presses=" << presses << " : " << screen->state() << std::endl;
    if (screen->list().measured < 3) return fail ("the first run measured fewer than three items");
    if (presses != 2) return fail ("the first run did not take two presses");

    // Three gaps with a prepare of the same format, then one without any prepare. Each cuts an item.
    const auto format = LiveTimingFixtureAccess::resultFormat (*chain.post.processor);
    for (int cycle = 1; cycle <= 4; ++cycle)
    {
        chain.post.processor->readProductSnapshots (chain.automatic, chain.signal);
        const auto kept = screen->list().measured;
        const auto run = screen->list().run;
        screen->restartDevice (cycle < 4 ? 350 : 120, cycle < 4);
        int releases = 0;
        if (! screen->until (30, [&] {
                if (chain.post.processor->signalMuteWaiting() && releases == 0)
                    releases += chain.post.processor->releaseSignalMute() ? 1 : 0;
                return screen->list().resumable && screen->list().continuing
                    && screen->button().getButtonText() == i18n::tr ("Resume") && screen->button().isEnabled(); }))
            return fail ("\"Resume\" was not offered after the device started again");
        std::cout << "continuation: restart " << cycle << (cycle < 4 ? " (prepare)" : " (no prepare)") << ", output released by button " << releases
                  << " : " << screen->state() << std::endl;
        if (screen->list().run != run || screen->list().measured < kept) return fail ("the cut list lost items");
        if (screen->list().measured != kept) return fail ("the item cut by the restart was counted");
        if (LiveTimingFixtureAccess::resultFormat (*chain.post.processor) != format) return fail ("the same format got another number");
        labels.clear();
        const int target = static_cast<int> (screen->list().measured) + 2;
        presses = screen->pressUntilMeasured (target, 120, cycle == 1, labels);
        std::cout << "continuation: after restart " << cycle << ", presses=" << presses << " : " << screen->state() << std::endl;
        if (static_cast<int> (screen->list().measured) < target) return fail ("the continued list did not go on");
        if (screen->list().run != run) return fail ("another list began instead of the cut one");
        if (presses != 2) return fail ("the continuation did not take two presses");
        if (labels[0] != i18n::tr ("Resume") || labels[1] != i18n::tr ("Start measurement"))
            return fail ("the button did not read Resume, then Start measurement");
    }

    // Another block size, sample rate or channel count: the list is dropped, as before.
    const struct { const char* what; double rate; int frames; bool stereo; } changes[] {
        { "block size", 48000, 1024, false }, { "sample rate", 96000, 512, false }, { "channel count", 48000, 512, true } };
    const auto prepare = [&] (double rate, int frames, bool stereo) {
        for (auto* rig : { &chain.pre, &chain.post })
        {
            rig->processor->releaseResources();
            juce::AudioProcessor::BusesLayout layout;
            const auto set = stereo ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::mono();
            layout.inputBuses.add (set), layout.outputBuses.add (set);
            if (! rig->processor->setBusesLayout (layout)) return false;
            prepareFixtureProcessor (*rig->processor, rate, frames);
        }
        chain.due = std::chrono::steady_clock::now();
        return true;
    };
    for (const auto& change : changes)
    {
        if (chain.post.processor->signalMuteWaiting()) chain.post.processor->releaseSignalMute();
        if (screen->list().measured == 0)
        {
            screen->pressUntilMeasured (1, 120, false, labels);
            if (screen->list().measured == 0) return fail ("no list to drop before the next format change");
        }
        const auto before = LiveTimingFixtureAccess::resultFormat (*chain.post.processor);
        if (! prepare (change.rate, change.frames, change.stereo)) return fail ("the layout was refused");
        if (LiveTimingFixtureAccess::resultFormat (*chain.post.processor) == before) return fail ("a new format kept the number");
        screen->until (2, [&] {
            LiveTimingFixtureAccess::service (*chain.post.processor);
            chain.post.processor->readProductSnapshots (chain.automatic, chain.signal);
            return screen->list().measured == 0;
        });
        std::cout << "continuation: " << change.what << " changed : " << screen->state() << std::endl;
        if (screen->list().measured != 0) return fail ("the list stayed after a format change");
        if (! prepare (48000, 512, false)) return fail ("the first layout was refused");
        screen->until (3, [] { return false; });
    }
    std::cout << "PASS: continuation after device restarts, and format changes drop the list : " << screen->state() << std::endl;
    return true;
}
}
