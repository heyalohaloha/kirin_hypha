#pragma once
// The product's own road for "why did SIGNAL stop": a real PRE and POST pair, a press,
// the PRE stops being run, the reason appears, and the next press clears it.
// The host is the stopped REAPER of ReaperStoppedTransportProductTest; nothing else is simulated.
#include "ReaperStoppedTransportProductTest.h"
#include "../src/signal/ProductWaitCause.h"
#include "../src/HostExecutableIdentity.h"
#include <chrono>
#include <iostream>
#include <thread>

namespace hypha::tests::stop_reason_take
{
struct Chain
{
    ProductTestClock clock; // the product's callback clock; advanced with real time
    reaper_stopped_transport::Rig pre { clock, KirinHyphaProcessorBase::Role::Pre, true };
    reaper_stopped_transport::Rig post { clock, KirinHyphaProcessorBase::Role::Post, true };
    juce::AudioBuffer<float> audio { 1, 512 };
    juce::MidiBuffer midi;
    std::chrono::steady_clock::time_point due = std::chrono::steady_clock::now();
    measure_face::AutoSnapshot automatic;
    measure_face::SignalSnapshot signal;
    int blocks = 0;
    // One block of the stopped chain in real time; the PRE's output feeds the POST.
    void block (bool runPre = true)
    {
        if (blocks++ % 4 == 0)
        {
            LiveTimingFixtureAccess::service (*pre.processor);
            LiveTimingFixtureAccess::service (*post.processor);
            post.processor->readProductSnapshots (automatic, signal);
        }
        audio.clear();
        if (runPre) pre.processor->processBlock (audio, midi);
        clock.advance (std::chrono::microseconds (20)); // no two callbacks of a DAW read the same instant
        post.processor->processBlock (audio, midi);
        clock.advanceBlock (512, 48000);
        due += std::chrono::nanoseconds (512 * 1'000'000'000LL / 48000);
        std::this_thread::sleep_until (due);
    }
    template <class Done> bool until (double seconds, Done done, bool runPre = true)
    {
        for (int i = 0; i < static_cast<int> (seconds * 94); ++i)
        {
            block (runPre);
            if (done()) return true;
        }
        return false;
    }
    bool press()
    {
        measure_face::ProductRequest request;
        request.generation = post.processor->signalUserGeneration();
        request.signal = signal.selection;
        return post.processor->requestProductMeasurement (request);
    }
    bool offered()
    {
        if (blocks % 94 == 0) std::fprintf (stderr, "TMPP offered gen=%llu can=%d plans=%d %s\n", (unsigned long long) post.processor->signalUserGeneration(), int (post.processor->signalUserCanStart()), int (signal.plans.size()), state().toRawUTF8());
        return post.processor->signalUserGeneration() != 0 && post.processor->signalUserCanStart()
            && ! signal.plans.empty();
    }
    // The product accepts a press only for an offer that has stayed visible for one second.
    bool steady (std::uint64_t& seen, int& held)
    {
        const auto now = offered() ? post.processor->signalUserGeneration() : 0;
        held = now != 0 && now == seen ? held + 1 : 0;
        seen = now;
        return held >= 141; // 1.5 s of 512-frame blocks
    }
    juce::String state()
    {
        return "status=" + signal.status + " why=" + juce::String (post.reason()) + " requested=" + juce::String ((int) signal.takeRequested)
             + " interrupted=" + juce::String ((int) signal.takeInterrupted) + " cause=" + juce::String ((int) signal.endCause);
    }
};

inline bool run()
{
    // A test program has no DAW version of its own, and a measurement is only offered to a named DAW.
    const hypha::host_identity::MeasureIdentity daw { hypha::host_identity::currentForMeasure (false).osBuild,
        hypha::host_identity::currentForMeasure (false).processArchitecture, "REAPER", "7.71" };
    const juce::ScopedValueSetter<const hypha::host_identity::MeasureIdentity*> standIn (hypha::host_identity::measureIdentityForTest, &daw);
    Chain chain;
    chain.pre.api.answersDevice = chain.post.api.answersDevice = true;
    chain.pre.api.answersTrack = chain.post.api.answersTrack = true;
    chain.post.api.parent = chain.pre.api.parent; // one project, so both read the same topology
    const auto fail = [&] (const char* what) { std::cerr << "stop reason take: " << what << " : " << chain.state() << std::endl; return false; };
    chain.post.processor->setMeasureModePreference (2);
    if (! chain.until (20, [&] { return hypha::tests::fixtureStorageReady (*chain.pre.processor)
                                     && hypha::tests::fixtureStorageReady (*chain.post.processor); })) return fail ("storage not ready");
    if (! chain.until (20, [&] { return chain.post.processor->setPairCandidate (chain.pre.processor->instanceId(), {}); }))
        return fail ("the pair was not accepted");
    std::uint64_t seen = 0;
    int held = 0;
    if (! chain.until (20, [&] { return chain.steady (seen, held); })) return fail ("no offer");
    if (! chain.press()) return fail ("the press was refused");
    chain.until (1.5, [&] { return false; });
    std::cout << "stop reason take: pressed : " << chain.state() << std::endl;
    if (chain.signal.endCause != 0) return fail ("a reason appeared while the PRE was running");
    if (! chain.until (10, [&] { return chain.signal.endCause != 0; }, false)) return fail ("no reason after the PRE stopped");
    // A take stopped before its receipt holds no reading, so nothing is offered to save.
    if (chain.signal.standaloneReceipt != 0 || chain.post.processor->measureFilePresentation() != 0)
        return fail ("a file is offered for a take stopped before its receipt");
    std::cout << "stop reason take: stopped : " << chain.state() << " word="
              << signal_product::wait_cause::word (static_cast<signal_product::wait_cause::Cause> (chain.signal.endCause)) << std::endl;
    // POST stays muted until the user takes the sound back, with the button on the screen.
    if (! chain.until (10, [&] { return chain.post.processor->signalMuteWaiting(); })) return fail ("no mute to release");
    if (! chain.post.processor->releaseSignalMute()) return fail ("the mute was not released");
    seen = 0; held = 0;
    if (! chain.until (20, [&] { return chain.steady (seen, held) && chain.signal.endCause != 0; }))
        return fail ("the reason did not stay until the next offer");
    if (! chain.press()) return fail ("the next press was refused");
    chain.block();
    chain.block(); chain.block(); chain.block(); chain.block();
    if (chain.signal.endCause != 0) return fail ("the next press did not clear the reason");
    // The quiet steps are read; the take goes on to its full level only with a second press.
    if (! chain.until (30, [&] { return chain.signal.status.startsWith ("PRESS "); })) return fail ("no second confirmation");
    seen = 0; held = 0;
    if (! chain.until (20, [&] { return chain.steady (seen, held); })) return fail ("no offer for the second confirmation");
    if (! chain.press()) return fail ("the second press was refused");
    // The next take runs to its receipt: the same gate the screen asks now offers the file.
    if (! chain.until (30, [&] { return chain.signal.standaloneReceipt != 0; })) return fail ("no receipt from a whole take");
    chain.block(); chain.block(); chain.block(); chain.block();
    if (chain.signal.receiptWords.isEmpty()) return fail ("the receipt's numbers are not kept");
    if (chain.signal.takeInterrupted) return fail ("a whole take reads as interrupted");
    if (chain.post.processor->measureFilePresentation() == 0) return fail ("no file is offered after the receipt");
    std::cout << "stop reason take: received : " << chain.signal.receiptWords << std::endl;
    std::cout << "PASS: stop reason take : " << chain.state() << std::endl;
    return true;
}
}
