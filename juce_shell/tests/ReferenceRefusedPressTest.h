#pragma once
#include "../src/reference_audition/ReferenceObservationTestHook.h"
#include "ReferenceReadBlockedTest.h"
#include <vector>

// macOS refuses a song and allows it again. Whoever of the role met the refusal, its worker or the message thread, ended
// what the older press had left: waiting for the DAW to start, held through a stop, chosen as the next song, or already
// sounding (INV-S58). Both are tried, and every sample of both channels is A until a press made after it.
inline void testReferenceRefusedPress (const juce::File& sandbox)
{
   #if JUCE_MAC
    namespace control = hypha::tests::reference_control;
    namespace revision = ref::revision_detail;
    const auto root = sandbox.getChildFile ("refused-press");
    require (root.createDirectory().wasOk(), "isolated refused-press fixture");
    {
        // A third Check whose song Kirin OS has not prepared: it is published, and there is nothing in it to play.
        auto preset = publishTwoCheckLibrary (root, 2, true);
        auto empty = preset["checks"][1].clone();
        empty.getDynamicObject()->setProperty ("check_id", "cccccccc-cccc-4ccc-8ccc-cccccccccccc");
        empty["candidates"][0].getDynamicObject()->setProperty ("preparation_status", "pending");
        empty["candidates"][0].getDynamicObject()->setProperty ("source_artifact", juce::var());
        preset["checks"].getArray()->add (empty);
        require (writeJson (root.getChildFile ("library/manifest.json"), libraryManifest (root, preset, 2)), "publish a third Check");
    }
    ref::ReferenceComparisonController c (root);
    control::stopWorkers (c); c.configure ({"refused-press-post", {}, 42, true}, 48000, 2);
    require (((juce::Thread&) control::sourceVisual (c, {})).stopThread (-1), "deterministic visual owner");
    struct Reset { ~Reset() { ref::sourceOpenErrorForTest.store (0); ref::sourceOpenErrorFileForTest.store (0);
                              revision::monitorClockOffsetMsForTest.store (0); } } reset;
    const auto idle = [] { require (revision::service().waitForIdle (std::chrono::seconds (30)), "the source check finishes"); };
    auto& runtime = control::roleFor (c, {2});
    juce::AudioBuffer<float> block (2, 512);
    int cursor = 0;
    bool startFirst = false; // the start is serviced before the role's worker has looked
    bool lowered = false;    // the user approved a lower A: one gain for both channels, never above 1
    const auto sample = [] (int ch, int n) { return 0.125f + static_cast<float> (n + 512 * ch) / 65536.0f; };
    const auto audioOnly = [&] (bool playing = true) { // one block, and nobody services the comparison
        for (int ch = 0; ch < 2; ++ch) for (int n = 0; n < 512; ++n) block.setSample (ch, n, sample (ch, n));
        c.observeTransport (cursor, true, playing); c.observeAInput (block, cursor, true, playing, true);
        const auto rendered = c.renderSelectedB (block, cursor, true, true, true);
        if (! rendered)
            for (int ch = 0; ch < 2; ++ch) for (int n = 0; n < 512; ++n)
            {
                const float heard = block.getSample (ch, n), gain = heard / sample (ch, n);
                require (lowered ? gain > 0.0f && gain <= 1.0f && std::abs (gain - block.getSample (0, n) / sample (0, n)) < 1.0e-5f
                                 : juce::exactlyEqual (heard, sample (ch, n)), "every A sample is preserved");
            }
        cursor += 512;
        return rendered;
    };
    const auto feed = [&] (bool playing = true) {
        const auto rendered = audioOnly (playing);
        if (startFirst) c.servicePendingAudition (-22, -6, true);
        control::service (c);
        if (! startFirst) c.servicePendingAudition (-22, -6, true);
        idle(); return rendered;
    };
    const auto heardWithin = [&] (int polls) { for (int poll = 0; poll < polls; ++poll) if (feed()) return true; return false; };
    const auto hears = [&] (const char* why) {
        juce::String polls;
        const auto mark = [&] { polls << (runtime.outputSelected() ? "s" : "-") << (runtime.hasHeldSelection() ? "h" : "-") << c.pendingSlot() << " "; };
        mark();
        for (int poll = 0; poll < 24; ++poll) { if (feed()) return; mark(); }
        const auto state = c.snapshot();
        throw std::runtime_error ((juce::String (why) + " / first " + juce::String (int (startFirst)) + " slot " + juce::String (c.pendingSlot())
            + " stage " + juce::String (int (state.pendingAudition.stage)) + " code " + state.pendingAudition.reasonCode
            + " role " + state.checkSelection->rejectionCode + " ready " + juce::String (int (state.checkReady))
            + " selected " + juce::String (int (runtime.outputSelected())) + " held " + juce::String (int (runtime.hasHeldSelection()))
            + " at " + juce::String (cursor) + " polls " + polls).toStdString());
    };
    const auto stop = [&] { for (int poll = 0; poll < 6; ++poll) require (! feed (false), "a stopped DAW plays A"); };
    const auto toA = [&] { c.selectA(); for (int poll = 0; poll < 6; ++poll) feed(); require (! feed(), "A"); };
    const auto press = [&] (const char* why) { require (c.requestAudition (2, -22, -6), why); };
    const auto refuseAndAllow = [&] (bool met = true) {
        const auto song = runtime.visualBinding().source;
        require (song != nullptr, "the song is published");
        const auto authority = revision::service().watch (*song);
        authority->confirmUnavailable (ref::sourceReadBlocked);
        if (met) { if (startFirst) c.serviceRefusals(); else control::service (c); }
        authority->unavailable.store (0, std::memory_order_release);
        control::sourceRetryDeadline (runtime, {}) = juce::Time::currentTimeMillis() - 1; // the role looks again now, not in seconds
    };
    c.setPresented (true); for (int poll = 0; poll < 6; ++poll) feed();
    const auto targets = c.snapshot().checkTargets;
    require (c.snapshot().checkReady && targets.size() >= 2, "two playable Checks are available");
    int chosen = 0;
    const auto chooseOther = [&] { chosen ^= 1; require (c.selectCheck (targets[chosen].id), "choose the other song"); };

    for (const bool order : { false, true })
    {
        startFirst = order;
        stop(); press ("a press while the DAW is stopped waits for its start");
        require (c.pendingSlot() == 2 && heardWithin (24), "positive control: the start plays the waiting press");
        toA(); stop(); press ("another press waits");
        refuseAndAllow();
        require (! heardWithin (24) && c.pendingSlot() == 0, "a press from before the refusal does not start");
        require (c.snapshot().pendingAudition.slot == 2 && c.snapshot().pendingAudition.reasonCode == ref::sourceReadInterrupted,
                 "and the reason is said, although the song is ready again");
        // Another song chosen: the answer about the one before it goes.
        chooseOther();
        for (int poll = 0; poll < 8; ++poll) feed();
        require (c.snapshot().pendingAudition.reasonCode.isEmpty(), "the reason ends with the choice it was about");
        chooseOther(); for (int poll = 0; poll < 8; ++poll) feed();
        press ("a press after it plays"); hears ("and is heard");

        // Met by the role, allowed again, and only then does the start that waited get its turn: it was asked for before.
        toA();
        {
            const auto song = runtime.visualBinding().source;
            const auto authority = revision::service().watch (*song);
            authority->confirmUnavailable (ref::sourceReadBlocked);
            require (! runtime.selectB (-22, -6), "the refusal is met");
            authority->unavailable.store (0, std::memory_order_release);
            require (! runtime.selectB (-22, -6) && ! runtime.outputSelected(), "a start does not begin over a refusal that was met");
            c.serviceRefusals();
            control::sourceRetryDeadline (runtime, {}) = juce::Time::currentTimeMillis() - 1;
            press ("a press after it was taken plays"); hears ("and is heard");
            // The last look was refused, not confirmed: what sounds goes on, and nothing begins.
            require (feed() && runtime.outputSelected(), "positive control: C sounds"); toA();
            authority->lookRefused.store (true, std::memory_order_release);
            require (! c.requestAudition (2, -22, -6) && c.snapshot().pendingAudition.reasonCode == ref::sourceReadBlocked,
                     "a song the last look was refused does not begin, and the reason is said");
            authority->lookRefused.store (false, std::memory_order_release);
            press ("a press after it plays"); hears ("and is heard");

            // Refused in the very look that was to make the press wait, and allowed again right after it: an answer, not a wait.
            // The first look of the press and the one that queues it are tried; no look of the monitor's own comes in between.
            static std::atomic<bool>* look; look = const_cast<std::atomic<bool>*> (&authority->lookRefused);
            static ref::ReferencePressStep refuses, allows; static int reached;
            require (revision::service().deferMonitorForTest (*song), "no look at C is under way");
            using Step = ref::ReferencePressStep;
            for (const auto& [from, until] : { std::pair { Step::pressLooks, Step::pressLooked }, std::pair { Step::queueLooks, Step::queueLooked } })
            {
            toA(); stop(); refuses = from; allows = until; reached = 0;
            ref::referencePressStepTestHook.store ([] (Step step) {
                if (step == refuses) { look->store (true, std::memory_order_release); ++reached; }
                if (step == allows) { look->store (false, std::memory_order_release); ++reached; } }, std::memory_order_release);
            const bool waits = c.requestAudition (2, -22, -6);
            ref::referencePressStepTestHook.store (nullptr, std::memory_order_release);
            require (reached == 2, "positive control: that look was refused, once");
            require (! waits && c.pendingSlot() == 0 && c.snapshot().pendingAudition.slot == 2
                         && c.snapshot().pendingAudition.reasonCode == ref::sourceReadInterrupted, "the refusal of that look is the answer");
            require (! heardWithin (12), "and nothing starts by itself when the DAW plays");
            press ("a press after it plays"); hears ("and is heard");
            }

            // Refused in the start; the file is allowed again; the next press comes where C has no song yet (FOLLOW A):
            // it waits for its place. The refusal that the press before it met is not its answer.
            toA(); reached = 0;
            ref::referenceTakeOverTestHook.store ([] (bool taken) { if (! taken) { look->store (true, std::memory_order_release); ++reached; } }, std::memory_order_release);
            const bool began = c.requestAudition (2, -22, -6);
            ref::referenceTakeOverTestHook.store (nullptr, std::memory_order_release);
            require (! began && reached == 1, "refused just before it takes over"); authority->lookRefused.store (false, std::memory_order_release);
            c.serviceRefusals(); c.setFollowA (true);
            cursor = 48000 * 600;
            for (int poll = 0; poll < 6; ++poll) feed();
            require (c.requestAudition (2, -22, -6) && c.pendingSlot() == 2, "a new press outside the song waits for it");
            cursor = 0; hears ("the same press plays once A is in the song"); toA();
            c.setFollowA (false); for (int poll = 0; poll < 8; ++poll) feed();
            revision::service().pollMonitorForTest (*song);
            press ("following A no more, a press plays"); hears ("and is heard");
        }

        // Chosen and pressed at once, before the new song is published: the press is for the new one.
        for (const bool playing : { false, true })
        {
            toA(); if (! playing) stop();
            const auto before = c.snapshot().checkSelection->playbackIdentity;
            chooseOther(); press ("press the song just chosen");
            hears ("it plays without another press");
            require (c.snapshot().checkSelection->playbackIdentity != before, "and it is the chosen one");
        }

        // The name of the choice is the same before and after it is published, and tells two sets apart.
        {
            const auto chosenBefore = c.pressNow (2).choice; chooseOther();
            const auto unpublished = c.pressNow (2).choice;
            for (int poll = 0; poll < 8; ++poll) feed();
            require (unpublished.isNotEmpty() && unpublished != chosenBefore && c.pressNow (2).choice == unpublished
                         && unpublished.startsWith (c.snapshot().checkSelection->presetId + "/"), "one song has one name");
        }

        // Refused at the very press while something else holds the output: told at once, and nothing waits for later.
        // A song chosen since is not refused with it.
        {
            press ("play it"); hears ("positive control: C sounds");
            const auto authority = revision::service().watch (*runtime.visualBinding().source);
            authority->lookRefused.store (true, std::memory_order_release);
            require (c.pressNow (2).refused && c.snapshot().refusedAside.slot == 2 && c.snapshot().refusedAside.reasonCode == ref::sourceReadBlocked
                         && runtime.outputSelected(), "only the last look was refused: C sounds on, with the reason beside it");
            authority->lookRefused.store (false, std::memory_order_release); toA();
            require (c.snapshot().refusedAside.slot == 0, "over with that look");
            authority->lookRefused.store (true, std::memory_order_release);
            const auto refused = c.pressNow (2);
            require (refused.refused && c.snapshot().pendingAudition.reasonCode == ref::sourceReadBlocked, "a refused press is answered at once");
            c.answerWaitedPress (refused);
            authority->lookRefused.store (false, std::memory_order_release);
            require (c.snapshot().pendingAudition.reasonCode == ref::sourceReadInterrupted, "allowed again before it is read, it is still answered");
            require (! c.requestAudition (2, -22, -6) && ! heardWithin (12), "allowed again, that press starts nothing");
            c.answerWaitedPress ({}); require (! c.pressNow (2).refused && c.snapshot().pendingAudition.slot == 0, "the next press takes that answer away");
            authority->lookRefused.store (true, std::memory_order_release);
            chooseOther(); const auto other = c.pressNow (2);
            require (! other.refused, "a song chosen since does not inherit the refusal");
            authority->lookRefused.store (false, std::memory_order_release);
            for (int poll = 0; poll < 8; ++poll) feed();
        }

        // The user then tries to choose something that is not there any more. That chose nothing, so the older wait
        // keeps its own number and does not start on the newer one.
        toA(); stop(); press ("a press waits again");
        refuseAndAllow();
        require (! c.selectCandidate ("not-in-the-list", "no-revision"), "choosing a song that is gone is refused");
        require (! heardWithin (24) && c.pendingSlot() == 0, "a failed choice does not renew the older press");

        // Pressed while something else holds the output (the end of an A/B): the number is taken at the press.
        auto waited = c.pressNow (2);
        c.answerWaitedPress (waited); press ("positive control: a press that waited elsewhere plays"); c.answerWaitedPress ({});
        hears ("and is heard");
        toA(); waited = c.pressNow (2);
        refuseAndAllow();
        c.answerWaitedPress (waited);
        require (! c.requestAudition (2, -22, -6), "a refusal during that wait was the answer");
        c.answerWaitedPress ({});
        for (int poll = 0; poll < 2; ++poll) feed();
        require (c.snapshot().pendingAudition.reasonCode == ref::sourceReadInterrupted, "and that is said");
        require (! heardWithin (24) && c.pendingSlot() == 0, "and nothing starts after the permission came back");
        press ("a new press plays"); hears ("and is heard");
        // Refused only in the look that receives the press that waited, and allowed again right after it: the same answer.
        toA(); waited = c.pressNow (2); c.answerWaitedPress (waited);
        {
            const auto source = runtime.visualBinding().source;
            static std::atomic<bool>* received; received = const_cast<std::atomic<bool>*> (&revision::service().watch (*source)->lookRefused);
            require (ref::revision_detail::service().deferMonitorForTest (*source), "no look at C is under way");
            received->store (true);
            ref::referencePressStepTestHook.store ([] (ref::ReferencePressStep step) { if (step == ref::ReferencePressStep::waitedLooked) received->store (false); });
            const bool begun = c.requestAudition (2, -22, -6);
            ref::referencePressStepTestHook.store (nullptr); c.answerWaitedPress ({}); ref::revision_detail::service().pollMonitorForTest (*source);
            require (! begun && ! received->load() && c.snapshot().pendingAudition.reasonCode == ref::sourceReadInterrupted, "that look is the answer"); }
        press ("and the next press plays"); hears ("and is heard");
        // Another song was chosen while the press waited: the press was for the one before it. Pressed before the new
        // song is ready, it is for the new one and plays that.
        toA(); waited = c.pressNow (2); chooseOther(); c.answerWaitedPress (waited);
        require (! c.requestAudition (2, -22, -6) && c.snapshot().pendingAudition.reasonCode == "reference_selection_changed",
                 "a press for the song before it does not play the new one, and says so");
        c.answerWaitedPress ({});
        require (! heardWithin (24) && c.pendingSlot() == 0, "not later either");
        chooseOther(); waited = c.pressNow (2);
        require (waited.playbackIdentity.isEmpty() && waited.selection == runtime.requestedGeneration(), "positive control: the chosen song is not ready yet");
        for (int poll = 0; poll < 8; ++poll) feed();
        c.answerWaitedPress (waited); press ("the press made for it stands"); c.answerWaitedPress ({});
        hears ("and is heard");

        stop(); require (runtime.hasHeldSelection() || runtime.outputSelected(), "positive control: a stop keeps C for the next start");
        refuseAndAllow();
        require (! heardWithin (24) && ! runtime.hasHeldSelection() && ! runtime.outputSelected(), "the choice held through a stop ends as well");
        press ("only a new press plays it"); hears ("and does");

        // Another song is chosen while the DAW is stopped and waits for its start. Pressing the waiting song again keeps
        // the wait; a refusal met ends it, and the press after it is a new one: it is not taken for the wait that ended.
        for (const bool refusedInWait : { false, true })
        {
            stop(); chooseOther();
            press ("press the song that is waited for");
            if (refusedInWait)
            {
                for (int poll = 0; poll < 8; ++poll) feed (false);
                refuseAndAllow();
                require (! heardWithin (24) && c.pendingSlot() == 0, "the wait for the next song ends with its refusal");
                press ("pressing it again is a new press");
            }
            hears ("and it is heard");
        }

        // Pressed again at once, before anybody of the role had met it: nothing had ended, and the press plays.
        refuseAndAllow (false);
        press ("a press right after the permission came back is accepted"); hears ("and plays");
        for (int poll = 0; poll < 12; ++poll) require (feed(), "and goes on: no later block takes it for the old one");
        toA();
    }

    // A is lowered for a song only so that it can play. Refused before it sounds, whoever meets it first, A goes back.
    for (const bool publishedFirst : { false, true })
    {
        toA(); require (c.requestAudition (2, -2, -1), "a loud A: C plays short of it");
        toA();
        require (c.requestAudition (2, -2, -1), "and the offer is there");
        c.selectA();
        const auto offered = *c.snapshot().checkSelection;
        require (offered.matchFailure == ref::MatchFailure::ceilingExceeded && offered.neededAttenuationDb < -1.0, "positive control: A has to come down");
        require (c.approveLowerAAndPlay ({ 2, offered.neededAttenuationDb, offered.playbackIdentity, offered.selectionGeneration, offered.matchFailureSerial })
                     == ref::LowerAApproval::lowered && c.heldAttenuationDb() < -1.0 && c.pendingSlot() == 2, "approved, and C waits for the ramp");
        if (publishedFirst) // C pressed again before it sounds: the same approval, on the new wait
            require (c.requestAudition (2, -2, -1) && c.pendingSlot() == 2 && c.heldAttenuationDb() < -1.0, "pressed again, C still waits on the lowered A");
        const auto song = runtime.visualBinding().source;
        idle(); ref::sourceOpenErrorForTest.store (EPERM); control::probeSourceNow (*song, 4000); idle();
        if (publishedFirst) for (int visit = 0; visit < 4; ++visit) { control::service (c); idle(); } // the role's worker says it first
        c.servicePendingAudition (-22, -6, true);
        require (juce::exactlyEqual (c.heldAttenuationDb(), 0.0) && c.pendingSlot() == 0 && ! runtime.outputSelected(), "A is back at its level and nothing waits");
        require (c.snapshot().pendingAudition.reasonCode == ref::sourceReadBlocked, "and the reason is macOS");
        ref::sourceOpenErrorForTest.store (0); control::probeSourceNow (*song); idle();
        for (int poll = 0; poll < 12; ++poll)
        { control::sourceRetryDeadline (runtime, {}) = juce::Time::currentTimeMillis() - 1; require (! feed(), "nothing starts when it is allowed again"); }
        press ("a press after it plays"); hears ("and is heard");
    }
    // The same between the start and the first block it sounds in.
    {
        toA(); require (c.requestAudition (2, -2, -1), "a loud A once more"); toA();
        require (c.requestAudition (2, -2, -1), "and the offer is there"); c.selectA();
        const auto offered = *c.snapshot().checkSelection;
        require (c.approveLowerAAndPlay ({ 2, offered.neededAttenuationDb, offered.playbackIdentity, offered.selectionGeneration, offered.matchFailureSerial })
                     == ref::LowerAApproval::lowered, "approved");
        lowered = true;
        for (int poll = 0; poll < 400 && ! runtime.outputSelected(); ++poll) feed();
        require (runtime.outputSelected() && c.heldAttenuationDb() < -1.0, "started, and no block of it has sounded");
        {
            // Pressed again while only the last look is refused: C goes on, so the level it was matched to stays.
            const auto song = runtime.visualBinding().source;
            require (song != nullptr && ref::revision_detail::service().deferMonitorForTest (*song), "no look at C is under way");
            const auto authority = ref::revision_detail::service().watch (*song);
            authority->lookRefused.store (true, std::memory_order_release);
            require (! c.requestAudition (2, -2, -1) && runtime.outputSelected() && c.heldAttenuationDb() < -1.0,
                     "a refused press leaves the start and its level alone");
            authority->lookRefused.store (false, std::memory_order_release);
            ref::revision_detail::service().pollMonitorForTest (*song);
        }
        refuseAndAllow(); c.serviceRefusals();
        require (juce::exactlyEqual (c.heldAttenuationDb(), 0.0) && ! runtime.outputSelected(), "A is back at its level");
        bool back = false;
        for (int poll = 0; poll < 400 && ! back; ++poll)
        { require (! feed(), "and nothing starts"); back = juce::exactlyEqual (block.getSample (0, 0), sample (0, 0)); }
        require (back, "A reaches that level"); lowered = false;
        require (! heardWithin (12), "and nothing starts then either");
        press ("a press after it plays"); hears ("and is heard");
    }
    // Pressed again when the approved start is due, and refused as the role takes the output over. Allowed again before
    // anybody looks once more, the approval still goes with that press.
    {
        toA(); require (c.requestAudition (2, -2, -1), "a loud A before the second press"); toA();
        require (c.requestAudition (2, -2, -1), "and the offer is there"); c.selectA();
        const auto offered = *c.snapshot().checkSelection;
        require (c.approveLowerAAndPlay ({ 2, offered.neededAttenuationDb, offered.playbackIdentity, offered.selectionGeneration, offered.matchFailureSerial })
                     == ref::LowerAApproval::lowered, "approved for the second press");
        lowered = true;
        for (int n = 0; n < 60; ++n) require (! audioOnly(), "A comes down and nobody has started C");
        const auto song = runtime.visualBinding().source;
        require (song != nullptr && ref::revision_detail::service().deferMonitorForTest (*song), "no look at C is under way");
        const auto authority = ref::revision_detail::service().watch (*song);
        static std::atomic<bool>* look; look = const_cast<std::atomic<bool>*> (&authority->lookRefused);
        static int steps; steps = 0;
        ref::referenceTakeOverTestHook.store ([] (bool taken) { if (taken) { look->store (true, std::memory_order_release); ++steps; } }, std::memory_order_release);
        ref::referencePressStepTestHook.store ([] (ref::ReferencePressStep step)
            { if (step == ref::ReferencePressStep::roleDidNotStart) { look->store (false, std::memory_order_release); ++steps; } }, std::memory_order_release);
        const bool began = c.requestAudition (2, -2, -1);
        ref::referenceTakeOverTestHook.store (nullptr, std::memory_order_release);
        ref::referencePressStepTestHook.store (nullptr, std::memory_order_release);
        require (steps == 2 && ! began && ! runtime.outputSelected(), "positive control: refused after C had taken over");
        require (juce::exactlyEqual (c.heldAttenuationDb(), 0.0) && c.pendingSlot() == 0, "A goes back with the press that was refused");
        ref::revision_detail::service().pollMonitorForTest (*song);
        for (int poll = 0; poll < 120; ++poll) require (! feed(), "and nothing starts");
        require (juce::exactlyEqual (block.getSample (0, 0), sample (0, 0)), "A sounds as it comes in"); lowered = false;
        // Pressed while stopped, and refused only in the very first look for that press: it is not kept for the DAW's start.
        for (int n = 0; n < 4; ++n) feed (false);
        require (ref::revision_detail::service().deferMonitorForTest (*song), "no look at C is under way");
        authority->lookRefused.store (true, std::memory_order_release); steps = 0;
        ref::referencePressStepTestHook.store ([] (ref::ReferencePressStep step)
            { if (step == ref::ReferencePressStep::firstLooked) { look->store (false, std::memory_order_release); ++steps; } }, std::memory_order_release);
        const bool kept = c.requestAudition (2, -22, -6);
        ref::referencePressStepTestHook.store (nullptr, std::memory_order_release);
        require (steps == 1 && ! kept && c.pendingSlot() == 0
                     && c.snapshot().pendingAudition.reasonCode == ref::sourceReadInterrupted, "the first look is the answer to that press");
        ref::revision_detail::service().pollMonitorForTest (*song);
        for (int poll = 0; poll < 12; ++poll) require (! feed(), "and it does not play when the DAW starts");
        press ("a press after it plays"); hears ("and is heard");
    }
    // Approved while C already sounds, short of A. The last blocks of that are not the approved start: refused before it, A
    // goes back. Refused after the approved start was heard, A stays as it was approved until the user returns it.
    for (const bool sounded : { false, true })
    {
        toA(); require (c.requestAudition (2, -2, -1), "a loud A again"); toA();
        require (c.requestAudition (2, -2, -1) && feed() && feed(), "positive control: C sounds, short of A");
        const auto offered = *c.snapshot().checkSelection;
        // One more block of what C sounded, in the middle of the approval: heard, but not at the approved level.
        static std::function<void()> between; static int blocksBetween; blocksBetween = 0;
        between = [&] { if (audioOnly()) ++blocksBetween; };
        ref::referencePressStepTestHook.store ([] (ref::ReferencePressStep step)
            { if (step == ref::ReferencePressStep::queueLooks && blocksBetween == 0) between(); }, std::memory_order_release);
        const auto approval = c.approveLowerAAndPlay ({ 2, offered.neededAttenuationDb, offered.playbackIdentity, offered.selectionGeneration, offered.matchFailureSerial });
        ref::referencePressStepTestHook.store (nullptr, std::memory_order_release);
        require (approval == ref::LowerAApproval::lowered && c.heldAttenuationDb() < -1.0, "approved while C sounds");
        require (blocksBetween == 1, "positive control: C was heard during the approval");
        lowered = true;
        const float level = static_cast<float> (std::pow (10.0, c.heldAttenuationDb() / 20.0));
        if (sounded)
        {
            for (int poll = 0; poll < 40; ++poll) feed();
            require (runtime.outputSelected() && feed(), "it plays on the lowered A");
        }
        else
        {
            feed();
            require (c.pendingSlot() == 2, "positive control: the approved start has not begun");
        }
        refuseAndAllow(); c.serviceRefusals();
        require ((c.heldAttenuationDb() < -1.0) == sounded && ! runtime.outputSelected() && c.pendingSlot() == 0, "A keeps its level exactly when the song was heard at it");
        const auto now = [&] { return block.getSample (0, 0) / sample (0, 0); };
        for (int poll = 0; poll < 120; ++poll) feed();
        require (! feed() && (sounded ? std::abs (now() - level) < 1.0e-4f : juce::exactlyEqual (block.getSample (0, 0), sample (0, 0))), "and that is what A sounds at");
        if (sounded)
        {
            c.returnAToNormalLevel();
            for (int poll = 0; poll < 120; ++poll) feed();
            require (juce::exactlyEqual (c.heldAttenuationDb(), 0.0) && juce::exactlyEqual (block.getSample (0, 0), sample (0, 0)), "RETURN brings it back");
        }
        lowered = false;
        press ("a press after it plays"); hears ("and is heard");
    }
    // FOLLOW A makes a waiting press start again on the new match, but not one that a refusal has ended.
    for (const bool refused : { false, true })
    {
        toA(); cursor = 0; stop(); press ("a press waits for the DAW");
        if (refused) refuseAndAllow();
        c.setFollowA (false, -22, -6);
        require (heardWithin (24) == ! refused, "the waiting press goes on, the refused one does not come back");
    }
    press ("a press plays"); hears ("and is heard"); toA();

    // FOLLOW A: the song just chosen is matched on the whole of A, not on the length of its Cue, and pressed outside the
    // song it takes A as it was at the press.
    {
        toA(); cursor = 0; c.setFollowA (true, -22, -6); for (int poll = 0; poll < 8; ++poll) feed();
        chooseOther(); press ("press the song just chosen, following A");
        require (c.pendingLiveWindowBlocks() == c.windowBlocksFor (2, true) && c.pendingLiveWindowBlocks() != c.windowBlocksFor (2, false),
                 "the wait for the publication already asks for the whole of A");
        control::service (c); idle(); c.servicePendingAudition (-22, -6, true);
        require (c.pendingLiveWindowBlocks() == c.windowBlocksFor (2, true), "and so does the wait after it");
        cursor = 0; hears ("it is heard inside the song"); toA();
        cursor = 480000; for (int poll = 0; poll < 8; ++poll) feed();
        chooseOther(); require (c.requestAudition (2, -26, -9), "press the song just chosen while A is past its end");
        for (int poll = 0; poll < 16; ++poll) require (! feed(), "A plays outside the song");
        cursor = 0; hears ("it starts once A is in the song");
        require (std::abs (c.snapshot().checkSelection->aIntegratedLoudness + 26.0) < 1.0e-9, "with A as it was at the press");
        toA(); cursor = 0; c.setFollowA (false, -22, -6); for (int poll = 0; poll < 8; ++poll) feed();
    }

    // Published, and nothing in it can be played: the press does not wait for ever.
    {
        toA(); require (c.selectCheck ("cccccccc-cccc-4ccc-8ccc-cccccccccccc"), "choose the Check without a prepared song");
        require (c.requestAudition (2, -22, -6), "a press on it waits until that is known");
        for (int poll = 0; poll < 12; ++poll) require (! feed(), "A plays");
        require (c.snapshot().checkSelection->rejectionCode == "reference_source_unavailable" && ! c.auditionHeld() && c.pendingSlot() == 0,
                 "a press on it ends when that is known");
        require (c.selectCheck (targets[chosen].id), "back to a song that plays"); for (int poll = 0; poll < 8; ++poll) feed();
        require (! heardWithin (12), "and nothing starts by itself");
    }

    // C plays and another song is chosen, which macOS refuses while it is being prepared. That was the answer to the
    // choice: A. Allowed later, the chosen song is ready and silent, and only a press plays it.
    press ("start the first song"); hears ("positive control: the first song plays");
    const auto next = root.getChildFile ("alternate.wav");
    ref::sourceOpenErrorFileForTest.store (next.getFullPathName().hashCode64());
    ref::sourceOpenErrorForTest.store (EPERM);
    revision::monitorClockOffsetMsForTest.fetch_add (301000); // what is known of the files is old: each is looked at again
    require (c.selectCheck (targets[1].id), "choose the next song while the first one plays");
    bool ended = false;
    for (int poll = 0; poll < 24; ++poll)
    {
        const bool heard = feed();
        revision::monitorClockOffsetMsForTest.fetch_add (4000);
        require (! (heard && ended), "the first song may go on until the refusal; after it, no block is anything but A");
        ended = ended || ! heard;
    }
    require (! feed() && ! runtime.outputSelected() && runtime.sourceRefused(), "the refusal of the chosen song returns to A");
    ref::sourceOpenErrorForTest.store (0);
    for (int poll = 0; poll < 24; ++poll)
    {
        control::sourceRetryDeadline (runtime, {}) = juce::Time::currentTimeMillis() - 1;
        require (! feed(), "allowing the chosen song starts nothing, neither it nor the first one");
    }
    require (c.snapshot().checkReady, "it is ready");
    press ("press the chosen song"); hears ("and it plays");

    // The engine is being built for another format: the PCM in hand is of the old one, so the next block is A without
    // the usual fade, nothing begins before the new format is there, and nothing begins by itself after it.
    c.holdForFormatChange (true);
    require (! feed(), "the very next block is A, with no fade of the old PCM");
    for (int poll = 0; poll < 8; ++poll) require (! feed() && ! runtime.outputSelected(), "nothing is heard while the format changes");
    const bool waits = c.requestAudition (2, -22, -6);
    for (int poll = 0; poll < 8; ++poll) require (! feed() && ! runtime.outputSelected(), "not even for a press");
    const bool kept = waits && c.pendingSlot() == 2;
    c.holdForFormatChange (false);
    require (heardWithin (24) == kept, "after it only a press that is still shown as waiting plays");
    c.selectA(); for (int poll = 0; poll < 12; ++poll) feed();
    require (! feed(), "and nothing by itself");
    press ("a press after the change"); hears ("plays again");
    c.selectA(); for (int poll = 0; poll < 4; ++poll) feed();
   #else
    juce::ignoreUnused (sandbox);
   #endif
}
