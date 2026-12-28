#pragma once
#include "ReferenceRetryControllerTest.h"
#include <cerrno>
#include <vector>

// macOS does not let the DAW read the song (12-26, Logic on a Mac whose Documents were refused to it): the
// role stops with that reason instead of verifying for ever, a press is answered and not held, A is never
// touched, and allowing the DAW is enough: the same choice becomes ready by itself and still starts nothing.
// The same holds when the refusal comes later, to a song that was ready and playing.
inline void testReferenceReadBlocked (const juce::File& sandbox)
{
   #if JUCE_MAC
    namespace control = hypha::tests::reference_control;
    namespace revision = ref::revision_detail;
    const auto root = sandbox.getChildFile ("read-blocked");
    require (root.createDirectory().wasOk(), "isolated refused-read fixture");
    publishTwoCheckLibrary (root, 2, true);
    ref::ReferenceComparisonController c (root);
    control::stopWorkers (c); c.configure ({"read-blocked-post", {}, 42, true}, 48000, 2);
    require (((juce::Thread&) control::sourceVisual (c, {})).stopThread (-1), "deterministic visual owner");
    struct Reset { ~Reset() { ref::sourceOpenErrorForTest.store (0); revision::monitorClockOffsetMsForTest.store (0); } } reset;
    const auto idle = [] { require (revision::service().waitForIdle (std::chrono::seconds (30)), "the source check finishes"); };
    ref::sourceOpenErrorForTest.store (EPERM);
    const auto before = juce::Time::currentTimeMillis(); // taken before the first look, so the three seconds have a floor
    c.setPresented (true); control::service (c); idle(); control::service (c);
    auto& runtime = control::roleFor (c, {2});
    const auto isRefused = [&] {
        const auto s = runtime.snapshot();
        if (s.state != ref::RuntimeState::rejected || s.rejectionCode != ref::sourceReadBlocked)
            std::cerr << "read blocked: state=" << static_cast<int> (s.state) << " reason=" << s.rejectionCode << '\n';
        return s.state == ref::RuntimeState::rejected && s.rejectionCode == ref::sourceReadBlocked;
    };
    require (isRefused(), "a read macOS refuses stops the role under its own name");
    const auto deadline = control::sourceRetryDeadline (runtime, {});
    require (deadline >= before + 3000 && deadline <= juce::Time::currentTimeMillis() + 3000, "the file is looked at again after three seconds");
    juce::AudioBuffer<float> block (2, 512);
    int cursor = 0;
    const auto feed = [&] (bool playing = true) {
        const auto sample = [&] (int ch, int n) { return 0.125f + static_cast<float> (n + 512 * ch) / 65536.0f; };
        for (int ch = 0; ch < 2; ++ch) for (int n = 0; n < 512; ++n) block.setSample (ch, n, sample (ch, n));
        c.observeTransport (cursor, true, playing); c.observeAInput (block, cursor, true, playing, true);
        const auto rendered = c.renderSelectedB (block, cursor, true, true, true);
        if (! rendered)
            for (int ch = 0; ch < 2; ++ch) for (int n = 0; n < 512; ++n)
                require (block.getSample (ch, n) == sample (ch, n), "every A sample is preserved");
        cursor += 512; control::service (c); c.servicePendingAudition (-22, -6, true); return rendered;
    };
    const auto pressIsRefused = [&] {
        for (int poll = 0; poll < 4; ++poll) require (! feed(), "a refused song renders nothing");
        require (! c.requestAudition (2, -22, -6), "a press is refused with the reason");
        const auto shown = c.snapshot().pendingAudition;
        require (shown.slot == 2 && ! shown.waiting() && shown.reasonCode == ref::sourceReadBlocked, "the press itself is answered on the screen");
        for (int poll = 0; poll < 4; ++poll) require (! feed() && c.pendingSlot() == 0, "a refused press is not held");
    };
    // macOS allows the DAW: ready by itself, silent, and the old "allow the DAW" is no longer shown.
    const auto allow = [&] (const char* why) {
        const auto generation = runtime.requestedGeneration();
        require (c.snapshot().pendingAudition.reasonCode == ref::sourceReadBlocked, "the reason is still there before the permission");
        ref::sourceOpenErrorForTest.store (0);
        control::sourceRetryDeadline (runtime, {}) = juce::Time::currentTimeMillis() - 1;
        for (int poll = 0; poll < 12; ++poll) { require (! feed(), "allowing the DAW starts no sound by itself"); idle(); }
        const auto s = c.snapshot();
        require (s.checkReady && runtime.requestedGeneration() == generation, why);
        require (s.pendingAudition.reasonCode != ref::sourceReadBlocked, "the reason ends with the refusal");
    };
    pressIsRefused();
    control::sourceRetryDeadline (runtime, {}) = juce::Time::currentTimeMillis() - 1;
    control::service (c); // before idle(): the new look may not have answered yet
    require (isRefused(), "looking again keeps the reason on the screen");
    idle(); control::service (c);
    require (isRefused(), "a second refusal says the same");
    allow ("the same choice is ready again");
    // Ready and playing. The next full look at the file is refused.
    require (c.requestAudition (2, -22, -6), "a press after the permission starts C");
    bool heard = false;
    for (int poll = 0; poll < 24 && ! heard; ++poll) heard = feed();
    require (heard, "positive control: C renders");
    idle(); ref::sourceOpenErrorForTest.store (EPERM);
    revision::monitorClockOffsetMsForTest.fetch_add (301000); // the five-minute look is due
    for (int poll = 0; poll < 6; ++poll)
    { feed(); idle(); revision::monitorClockOffsetMsForTest.fetch_add (4000); }
    require (isRefused(), "a refusal after the song was ready carries the same reason");
    pressIsRefused();
    allow ("the song that was ready is ready again");
    // Refused with another modification time on the file: the shared look runs on after the role's own has ended.
    ref::sourceOpenErrorForTest.store (EPERM);
    revision::monitorClockOffsetMsForTest.fetch_add (301000);
    for (int poll = 0; poll < 6; ++poll) { feed(); idle(); revision::monitorClockOffsetMsForTest.fetch_add (4000); }
    require (isRefused(), "refused once more");
    const auto song = root.getChildFile ("source.wav");
    require (song.setLastModificationTime (song.getLastModificationTime() + juce::RelativeTime::seconds (7)), "the same bytes, saved again");
    for (int poll = 0; poll < 24; ++poll)
    {
        control::sourceRetryDeadline (runtime, {}) = juce::Time::currentTimeMillis() - 1;
        control::service (c);
        require (isRefused(), "while no look has come back the reason stays on the screen");
        if (poll % 2 == 1) { idle(); control::service (c); require (isRefused(), "and after another refusal too"); }
    }
    pressIsRefused();
    allow ("the file that was saved again is ready");
    // Refused while it plays: A in the very next block, before any worker. Allowed again: silent until a press.
    const auto playing = runtime.visualBinding().source;
    require (playing != nullptr, "the ready song is published");
    require (c.requestAudition (2, -22, -6), "a press starts C again");
    heard = false;
    for (int poll = 0; poll < 24 && ! heard; ++poll) heard = feed();
    require (heard && runtime.outputSelected(), "positive control: C renders again");
    ref::RuntimeV2SourceRepository monitor (juce::File {});
    const auto refuse = [&] {
        idle(); ref::sourceOpenErrorForTest.store (EPERM); control::probeSourceNow (*playing, 4000);
        require (monitor.verifySourceRevision (*playing) == ref::sourceReadBlocked, "macOS refuses it between two visits");
        idle();
    };
    const auto allowAgain = [&] {
        ref::sourceOpenErrorForTest.store (0); control::probeSourceNow (*playing);
        require (monitor.verifySourceRevision (*playing).isEmpty(), "and allows it again before the next one");
        control::sourceRetryDeadline (runtime, {}) = juce::Time::currentTimeMillis() - 1; // the role looks again now, not in seconds
        idle();
    };
    refuse();
    require (runtime.outputSelected(), "no worker has looked yet");
    require (! feed() && ! runtime.outputSelected(), "the very next block is A, and the visit after it ends the choice");
    allowAgain();
    for (int poll = 0; poll < 12; ++poll) { require (! feed(), "a permission that came back does not bring the old output back"); idle(); }
    require (c.requestAudition (2, -22, -6), "only a new press plays it");
    heard = false;
    for (int poll = 0; poll < 24 && ! heard; ++poll) heard = feed();
    require (heard, "and it does");
    // The same while the DAW is stopped and C is held for the next start, whoever meets it: the worker or the window.
    for (const bool workerFirst : { true, false })
    {
        for (int poll = 0; poll < 6; ++poll) { require (! feed (false), "a stopped DAW plays A"); idle(); }
        require (runtime.hasHeldSelection() || runtime.outputSelected(), "positive control: the stop keeps C for the next start");
        refuse();
        if (workerFirst) control::service (c); else c.serviceRefusals();
        require (! runtime.hasHeldSelection(), "the held choice ends with the refusal");
        allowAgain();
        for (int poll = 0; poll < 12; ++poll) { require (! feed(), "starting the DAW does not bring the refused song back"); idle(); }
        require (! runtime.hasHeldSelection() && ! runtime.outputSelected(), "nothing of the old choice is left");
        require (c.requestAudition (2, -22, -6), "only a new press plays it");
        heard = false;
        for (int poll = 0; poll < 24 && ! heard; ++poll) heard = feed();
        require (heard, "and it does, from the same bank");
    }
    // Positive control: a stop without a refusal still comes back by itself.
    for (int poll = 0; poll < 6; ++poll) { feed (false); idle(); }
    heard = false;
    for (int poll = 0; poll < 24 && ! heard; ++poll) heard = feed();
    require (heard, "an ordinary stop and start brings C back");
    c.selectA(); for (int poll = 0; poll < 4; ++poll) feed();
   #else
    juce::ignoreUnused (sandbox);
   #endif
}

// The monitor finds the refusal first, on a song still published as ready. The press is answered and shown, serviced
// only as the processor does, ends with the refusal, and a later refusal without a press does not bring it back.
inline void testReferenceReadBlockedAnswerEnds (const juce::File& sandbox)
{
   #if JUCE_MAC
    namespace control = hypha::tests::reference_control;
    namespace revision = ref::revision_detail;
    const auto root = sandbox.getChildFile ("read-blocked-answer");
    require (root.createDirectory().wasOk(), "isolated refused-answer fixture");
    publishTwoCheckLibrary (root, 2, true);
    ref::ReferenceComparisonController c (root);
    control::stopWorkers (c); c.configure ({"read-blocked-answer-post", {}, 42, true}, 48000, 2);
    require (((juce::Thread&) control::sourceVisual (c, {})).stopThread (-1), "deterministic visual owner");
    struct Reset { ~Reset() { ref::sourceOpenErrorForTest.store (0); revision::monitorClockOffsetMsForTest.store (0); } } reset;
    const auto idle = [] { require (revision::service().waitForIdle (std::chrono::seconds (30)), "the source check finishes"); };
    auto& runtime = control::roleFor (c, {2});
    const auto tick = [&] { if (c.pendingAuditionNeedsService()) c.servicePendingAudition (-22, -6, true); else c.serviceRefusals(); };
    const auto visits = [&] (int count) {
        for (int poll = 0; poll < count; ++poll)
        {
            control::sourceRetryDeadline (runtime, {}) = juce::Time::currentTimeMillis() - 1;
            c.observeTransport (0, true, true); control::service (c); idle(); tick();
        }
    };
    const auto shown = [&] { return c.snapshot().pendingAudition; };
    c.setPresented (true); visits (6);
    const auto song = runtime.visualBinding().source;
    require (c.snapshot().checkReady && song != nullptr, "C is ready");
    ref::RuntimeV2SourceRepository monitor (juce::File {});
    ref::sourceOpenErrorForTest.store (EPERM); control::probeSourceNow (*song, 4000);
    require (monitor.verifySourceRevision (*song) == ref::sourceReadBlocked && runtime.snapshot().rejectionCode.isEmpty(),
             "only the monitor knows so far");
    require (! c.requestAudition (2, -22, -6), "the press is refused");
    require (shown().slot == 2 && shown().reasonCode == ref::sourceReadBlocked, "and answered before the role looks");
    require (! c.pendingAuditionNeedsService(), "an answer that is only shown does not keep the fast timer");
    tick(); require (shown().reasonCode == ref::sourceReadBlocked, "servicing it does not take it for an old one");
    // Allowed and refused once more before anybody looked: that is another refusal, and nobody has pressed for it.
    ref::sourceOpenErrorForTest.store (0); control::probeSourceNow (*song);
    require (monitor.verifySourceRevision (*song).isEmpty(), "allowed in between");
    ref::sourceOpenErrorForTest.store (EPERM); control::probeSourceNow (*song, 4000);
    require (monitor.verifySourceRevision (*song) == ref::sourceReadBlocked && ! shown().refused(), "the old answer is not shown for it");
    tick(); require (! c.requestAudition (2, -22, -6) && shown().refused(), "a press for this one is answered again");
    revision::monitorClockOffsetMsForTest.fetch_add (301000);
    for (int poll = 0; poll < 4; ++poll) { visits (1); revision::monitorClockOffsetMsForTest.fetch_add (4000); }
    require (runtime.snapshot().rejectionCode == ref::sourceReadBlocked && shown().reasonCode == ref::sourceReadBlocked,
             "the role's own look says the same and the answer stays");
    ref::sourceOpenErrorForTest.store (0); visits (12);
    require (c.snapshot().checkReady && shown().reasonCode != ref::sourceReadBlocked, "the permission ends it");
    ref::sourceOpenErrorForTest.store (EPERM); revision::monitorClockOffsetMsForTest.fetch_add (301000);
    for (int poll = 0; poll < 6; ++poll)
    {
        visits (1); revision::monitorClockOffsetMsForTest.fetch_add (4000);
        require (! shown().refused(), "a refusal nobody pressed for does not bring the old answer back");
    }
    require (runtime.snapshot().rejectionCode == ref::sourceReadBlocked, "positive control: refused again");
   #else
    juce::ignoreUnused (sandbox);
   #endif
}

// The song still heard while the next one is awaited is refused: A comes back, and allowing that song again
// starts nothing. The next song, which the user chose, is the only one that may still follow.
// refusedInside: the refusal is found, and A is back, while the choice itself is still being made.
inline void testReferenceReadBlockedWhileSwitching (const juce::File& sandbox, bool refusedInside = false)
{
   #if JUCE_MAC
    namespace control = hypha::tests::reference_control;
    namespace revision = ref::revision_detail;
    const auto root = sandbox.getChildFile (refusedInside ? "read-blocked-inside-switch" : "read-blocked-switch");
    require (root.createDirectory().wasOk(), "isolated refused-switch fixture");
    publishTwoCheckLibrary (root, 2, true);
    ref::ReferenceComparisonController c (root);
    control::stopWorkers (c); c.configure ({"read-blocked-switch-post", {}, 42, true}, 48000, 2);
    require (((juce::Thread&) control::sourceVisual (c, {})).stopThread (-1), "deterministic visual owner");
    struct Reset { ~Reset() { ref::sourceOpenErrorForTest.store (0); ref::sourceOpenErrorFileForTest.store (0);
                              revision::monitorClockOffsetMsForTest.store (0); } } reset;
    const auto idle = [] { require (revision::service().waitForIdle (std::chrono::seconds (30)), "the source check finishes"); };
    c.setPresented (true); control::service (c); c.observeTransport (0, true, true); control::service (c); idle(); control::service (c);
    auto& runtime = control::roleFor (c, {2});
    juce::AudioBuffer<float> block (2, 512);
    int cursor = 0;
    const auto feed = [&] {
        for (int ch = 0; ch < 2; ++ch) juce::FloatVectorOperations::fill (block.getWritePointer (ch), 0.125f, 512);
        c.observeTransport (cursor, true, true); c.observeAInput (block, cursor, true, true, true);
        const bool rendered = c.renderSelectedB (block, cursor, true, true, true);
        if (! rendered)
            for (int ch = 0; ch < 2; ++ch) for (int n = 0; n < 512; ++n)
                require (juce::exactlyEqual (block.getSample (ch, n), 0.125f), "every A sample is preserved");
        cursor += 512; control::service (c); c.servicePendingAudition (-22, -6, true); return rendered;
    };
    const auto before = c.snapshot();
    require (before.checkReady && before.checkTargets.size() >= 2, "two playable Checks are available");
    require (c.requestAudition (2, -22, -6), "start C explicitly");
    bool heard = false;
    for (int poll = 0; poll < 24 && ! heard; ++poll) heard = feed();
    require (heard, "positive control: C renders before switching");
    // A is 0.125, the old song 0.25, the next one 0.5. The way from A into a song is the same for all of them, so the
    // first start of the old song says what every sample of the next one has to be; a piece of the old one is not.
    std::vector<float> rise;
    const auto riseOf = [&] (float song) {
        bool settled = true;
        for (int n = 0; n < 512; ++n)
        {
            const auto at = (block.getSample (0, n) - 0.125f) / (song - 0.125f);
            rise.push_back (at); settled = settled && std::abs (at - 1.0f) < 1.0e-4f;
        }
        return settled;
    };
    for (bool settled = riseOf (0.25f); ! settled && rise.size() < 512 * 64;) { require (feed(), "C goes on"); settled = riseOf (0.25f); }
    const auto isA = [&] {
        for (int ch = 0; ch < 2; ++ch) for (int n = 0; n < 512; ++n) if (! juce::exactlyEqual (block.getSample (ch, n), 0.125f)) return false;
        return true;
    };
    const auto onlyNextFollows = [&] (const auto& step) {
        size_t at = 0;
        for (int poll = 0; poll < 90 && at < rise.size() + 1024; ++poll)
        {
            step();
            if (at == 0 && isA()) continue;
            for (int n = 0; n < 512; ++n, ++at)
                for (int ch = 0; ch < 2; ++ch)
                    require (std::abs (block.getSample (ch, n) - (0.125f + 0.375f * (at < rise.size() ? rise[at] : 1.0f))) < 2.0e-4f,
                             "every sample after A is the chosen song's, on both channels: nothing of the refused one");
        }
        const auto now = c.snapshot();
        require (at >= rise.size() + 1024 && runtime.outputSelected() && now.audibleComparisonSlot == 2,
                 "the PCM that follows is the chosen song's");
        require (now.checkSelection->checkId + "/" + now.checkSelection->candidateId == before.checkTargets[1].id,
                 "and the published choice is that song");
        c.selectA(); feed();
    };
    if (refusedInside)
    {
        const auto old = runtime.visualBinding().source;
        require (old != nullptr, "the song being heard is published");
        c.setBeforeCheckCommitForTest ([&] {
            ref::sourceOpenErrorFileForTest.store (root.getChildFile ("source.wav").getFullPathName().hashCode64());
            ref::sourceOpenErrorForTest.store (EPERM); control::probeSourceNow (*old, 4000);
            for (int poll = 0; poll < 6 && runtime.outputSelected(); ++poll) { control::service (c); idle(); }
            require (! runtime.outputSelected(), "A is back before the choice is complete");
        });
        require (c.selectCheck (before.checkTargets[1].id), "choose the next C while C plays");
        c.setBeforeCheckCommitForTest ({});
        require (! runtime.outputSelected() && ! feed(), "the block after the refusal is A, every sample of both channels");
        onlyNextFollows ([&] { feed(); idle(); });
        return;
    }
    // The next song is away for a while. The one that plays goes on.
    const auto file = root.getChildFile ("alternate.wav"), saved = root.getChildFile ("held.wav");
    require (file.moveFileTo (saved), "the next song cannot be read yet");
    require (c.selectCheck (before.checkTargets[1].id), "choose the next C while C plays");
    for (int poll = 0; poll < 4; ++poll) { require (feed(), "the verified C goes on while the next one is awaited"); idle(); }
    // Now macOS refuses the one that plays; the five-minute look finds it.
    ref::sourceOpenErrorFileForTest.store (root.getChildFile ("source.wav").getFullPathName().hashCode64());
    ref::sourceOpenErrorForTest.store (EPERM);
    const auto lookAgain = [&] (int polls) {
        bool any = false;
        for (int poll = 0; poll < polls; ++poll)
        {
            control::sourceRetryDeadline (runtime, {}) = juce::Time::currentTimeMillis() - 1;
            any = feed() || any; idle(); revision::monitorClockOffsetMsForTest.fetch_add (4000);
        }
        return any;
    };
    revision::monitorClockOffsetMsForTest.fetch_add (301000);
    lookAgain (6);
    require (! feed() && ! runtime.outputSelected(), "a refusal of the song still heard returns to A");
    // Allowed again, with the next song still away: silent, and not selected, however long it lasts.
    ref::sourceOpenErrorForTest.store (0);
    require (! lookAgain (12) && ! runtime.outputSelected(), "the refused song does not start again by itself");
    const auto published = [&] { const auto source = runtime.visualBinding().source; return source ? juce::File (source->absolutePath).getFileName() : juce::String(); };
    const auto chosen = c.snapshot();
    require (chosen.checkSelection->checkId + "/" + chosen.checkSelection->candidateId == before.checkTargets[1].id && ! chosen.checkReady,
             "the next song stays chosen and is not ready");
    require (published() != file.getFileName(), "the next song has not been published");
    // The next song comes back. Only that one may be heard.
    require (saved.moveFileTo (file), "the next song can be read");
    onlyNextFollows ([&] { lookAgain (1); });
    require (published() == file.getFileName(), "and it is the file that came back");
   #else
    juce::ignoreUnused (sandbox);
   #endif
}
