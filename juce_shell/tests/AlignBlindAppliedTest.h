#pragma once
#include <iostream>
#include <vector>
#include "AlignChainProductTest.h"

namespace aax_analysis_product
{
inline void blindFallbackDoesNotCountAsHeard (int channels, bool bypass)
{
    using namespace hypha::live_compare;
    // A receipt interrupted by a new correction cannot lend old frames to the new request.
    BlindHearingFrames receipts;
    const auto original = receipts.generation();
    receipts.observe (original, 17, 256, 240, true, true); // symmetric transition
    receipts.observe (original, 17, 256, 240, true, true);
    require (receipts.read().valid && receipts.read().first == 256 && receipts.read().second == 0,
             "only stable audible frames are published");
    receipts.beginChange();
    require (!receipts.read().valid, "a correction publication closes the old receipt");
    receipts.observe (original, 17, 256, 240, true, true); // interrupted old callback
    receipts.endChange();
    require (!receipts.read().valid, "old callbacks cannot attest the new correction");
    const auto current = receipts.generation();
    receipts.observe (current, 25, 256, 240, true, true);
    receipts.observe (current, 25, 256, 240, true, true);
    require (receipts.read().valid && receipts.read().command == 25 && receipts.read().first == 256,
             "the new command owns only its own stable frames");
    receipts.observe (current, 27, 256, 240, true, true);
    receipts.observe (current, 27, 256, 240, true, true);
    require (receipts.read().first == 256 && receipts.read().second == 256,
             "a source switch preserves both audible counts even without an intervening read");
    receipts.observe (current, (std::uint64_t (1) << 32) | 27, 256, 240, true, true);
    receipts.observe (current, (std::uint64_t (1) << 32) | 27, 256, 240, true, true);
    require (receipts.read().first == 0 && receipts.read().second == 256,
             "a new trial cannot inherit either source's frames");
    std::vector<int> notices[2];
    for (int assignment = 0; assignment < 2; ++assignment)
    {
        ChunkedPost chain (channels);
        chain.setDelay (512); chain.auditOutput = false;
        auto& post = *chain.post;
        selectPreparedPair (chain, "select the chain");
        require (post.beginLiveBlind() == StartResult::started, "BLIND starts");
        chain.until (400, [&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; }, "BLIND prepares");
        LiveTimingFixtureAccess::assignBlind (post, assignment == 0);
        require (post.selectLiveBlind (1), "select the first anonymous source");
        chain.run (80); LiveTimingFixtureAccess::deferContentMonitorForTest (post);
        require (LiveTimingFixtureAccess::confirmAlignmentForTest (post, 1200), "a correction settles");
        chain.run (35);
        require (LiveTimingFixtureAccess::awaitingAlignmentListener (post), "the correction is still announced");
        if (bypass) post.getBypassParameter()->setValue (1.0f); else chain.postClock.available = false;
        require (post.selectLiveBlind (2), "switch source while callbacks continue through the fault");
        for (int i = 0; i < 35; ++i)
        {
            chain.chunk(); const auto status = post.liveBlindStatus();
            notices[assignment].push_back ((status.contentUnmeasured ? 1 : 0) + (status.contentUnapplied ? 2 : 0));
        }
        require (LiveTimingFixtureAccess::awaitingAlignmentListener (post), "fallback POST does not count as hearing the source");
        if (bypass) post.getBypassParameter()->setValue (0.0f); else chain.postClock.available = true;
        for (int i = 0; i < 90; ++i)
        {
            chain.chunk(); const auto status = post.liveBlindStatus();
            notices[assignment].push_back ((status.contentUnmeasured ? 1 : 0) + (status.contentUnapplied ? 2 : 0));
        }
        require (LiveTimingFixtureAccess::awaitingAlignmentListener (post), "one recovered source cannot lend frames to the former position");
        require (post.selectLiveBlind (1), "hear the initial source again at the new position");
        chain.run (35);
        require (!LiveTimingFixtureAccess::awaitingAlignmentListener (post), "the notice ends after both actually play at the new position");
    }
    require (notices[0] == notices[1], "fault and recovery notices do not reveal the anonymous assignment");
    if (! bypass)
    for (const bool firstPre : { false, true })
    {
        ChunkedPost chain (channels); chain.setDelay (512); chain.auditOutput = false;
        auto& post = *chain.post;
        selectPreparedPair (chain, "select the chain");
        require (post.beginLiveBlind() == StartResult::started, "BLIND starts");
        chain.until (400, [&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; }, "BLIND prepares");
        LiveTimingFixtureAccess::assignBlind (post, firstPre);
        require (post.selectLiveBlind (1), "select the first source");
        chain.run (80); LiveTimingFixtureAccess::deferContentMonitorForTest (post);
        require (LiveTimingFixtureAccess::confirmAlignmentForTest (post, 1200), "a correction settles");
        for (int i = 0; i < 30; ++i) chain.chunk (false); // the correction is known but neither source earns a head start
        require (post.selectLiveBlind (2), "switch at the new hearing window");
        for (int i = 0; i < 35; ++i) chain.chunk (false); // good frames not yet read by service
        require (post.selectLiveBlind (1), "return before service reads the other source");
        chain.run (35);
        require (! LiveTimingFixtureAccess::awaitingAlignmentListener (post),
                 "audible frames from both commands survive a delayed service");
    }
}
inline void blindRepeatedCorrectionRestartsHearing (int channels)
{
    using namespace hypha::live_compare;
    for (const bool firstPre : { false, true })
    for (const std::int64_t next : { std::int64_t (0), std::int64_t (2400) })
    {
        ChunkedPost chain (channels);
        chain.setDelay (512);
        auto& post = *chain.post;
        selectPreparedPair (chain, "select the chain");
        require (post.beginLiveBlind() == StartResult::started, "BLIND starts");
        chain.until (400, [&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; }, "BLIND prepares");
        LiveTimingFixtureAccess::assignBlind (post, firstPre);
        const int postSource = firstPre ? 2 : 1;
        require (post.selectLiveBlind (postSource), "select POST anonymously");
        chain.run (80);
        LiveTimingFixtureAccess::deferContentMonitorForTest (post);
        require (LiveTimingFixtureAccess::confirmAlignmentForTest (post, 1200), "first correction settles");
        chain.run (35);
        require (post.liveBlindStatus().contentUnapplied, "first change is told while one source plays");
        require (post.selectLiveBlind (3 - postSource), "return to PRE");
        chain.run (2);
        require (LiveTimingFixtureAccess::confirmAlignmentForTest (post, next), "second correction settles on PRE");
        chain.run (35);
        require (post.liveBlindStatus().contentUnapplied, "the second change requires both sources again");
        for (int i = 0; i < 4; ++i)
        {
            require (LiveTimingFixtureAccess::confirmAlignmentForTest (post, next), "the same estimate is confirmed again");
            chain.run (7);
        }
        require (post.selectLiveBlind (postSource), "switch away from PRE again");
        chain.run (35);
        require (post.liveBlindStatus().contentUnapplied, "POST alone does not credit the held old PRE position");
        require (post.selectLiveBlind (3 - postSource), "hear the new PRE position");
        chain.run (35);
        require (! post.liveBlindStatus().contentUnapplied, "same estimates do not restart the hearing count");
    }
}
// Use the real processor with a synthetic timing ring. The selected PRE stays at the old address,
// even though an exact new correction was published. The fixture's per-sample oracle stays active.
inline void blindReportedLatencyChangesDoNotEarnHearing (int channels)
{
    using namespace hypha::live_compare;
    for (const auto [from, to] : { std::pair { 4096, 0 }, std::pair { 0, 4096 } })
    {
        ChunkedPost chain (channels);
        chain.setDelay (512); chain.contentK = 512 + from;
        auto& post = *chain.post;
        selectPreparedPair (chain, "select the synthetic pair for the reported latency change");
        require (post.beginLiveBlind() == StartResult::started, "the reported-latency trial starts");
        chain.until (400, [&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; },
                     "the reported-latency trial prepares");
        LiveTimingFixtureAccess::assignBlind (post, true);
        require (post.selectLiveBlind (2), "hear initial POST before taking the old PRE address");
        chain.run (80);
        LiveTimingFixtureAccess::deferContentMonitorForTest (post);
        require (LiveTimingFixtureAccess::confirmAlignmentForTest (post, from), "old AAX-style correction confirmed");
        chain.run (80);
        require (post.selectLiveBlind (1), "hold PRE at the old address");
        chain.run (40);
        require (post.liveCompareStatus().preAudible && post.liveCompareAlignFrames() == from, "old address is really sounding");
        LiveTimingFixtureAccess::assignBlind (post, true); // exact fresh played epoch; same selected PCM path
        chain.contentK = 512 + to; // as in the trace, audio relation changes without changing K
        require (LiveTimingFixtureAccess::confirmAlignmentForTest (post, to), "new correction publishes without moving active PRE");
        chain.run (40);
        require (post.liveBlindStatus().trial.audible == 1 && (post.liveBlindStatus().trial.played & 1) == 0,
                 "old-address PRE truly sounds but earns no fresh played bit");
        require (post.liveCompareAlignFrames() == from && post.liveBlindStatus().contentUnapplied,
                 "the old address and delay notice both survive; no timing cue gives the result away");
        require (post.selectLiveBlind (2), "switch away from active PRE");
        chain.run (40);
        require (post.liveBlindStatus().contentUnapplied, "one newly heard source leaves the notice");
        require (post.selectLiveBlind (1), "hear PRE at the new address");
        chain.run (40);
        require (!post.liveBlindStatus().contentUnapplied && post.liveCompareAlignFrames() == to,
                 "both freshly heard sources clear the notice without moving under PRE");
        const auto originalMask = post.liveBlindStatus().trial.played;
        const auto correction = LiveTimingFixtureAccess::blindCorrectionGenerationForTest (post);
        require (originalMask == 3 && LiveTimingFixtureAccess::confirmAlignmentForTest (post, to, true),
                 "both sides were heard before the same-address verification change");
        require (LiveTimingFixtureAccess::blindCorrectionGenerationForTest (post) == correction
                 && post.liveBlindStatus().trial.played == 3,
                 "same K and correction retain both credits when per-block verification changes");
        require (LiveTimingFixtureAccess::prepareAlignmentForTest (post)
                     .requestFor (LiveTimingFixtureAccess::alignmentContextForTest (post)).verifySamples,
                 "same-position repeated audio still requests per-block verification");
        LiveTimingFixtureAccess::advanceBlindCreditSequenceForTest (post);
        const auto torn = post.liveBlindStatus().trial;
        require (!torn.creditCoherent && !torn.needsRelisten && torn.played == 0 && !post.revealLiveBlind(),
                 "transient receipt publication refuses REVEAL without announcing a change");
        LiveTimingFixtureAccess::advanceBlindCreditSequenceForTest (post);
        require (post.liveBlindStatus().trial.played == 3, "coherent receipts return without new audition");
        require (LiveTimingFixtureAccess::confirmAlignmentForTest (post, from)
                 && post.liveBlindStatus().contentUnapplied && ! post.revealLiveBlind(),
                 "a newly confirmed correction revokes both old-position credits");
        chain.run (10);
        chain.clean ("the existing renderer keeps exact stable samples and the fade oracle in every case");
    }
}
// Keep the non-RT content service paused while the renderer changes clocks and is
// handed a fresh estimate. Playing the held address is not a receipt for that estimate.
inline void blindBoundarySwitchIntoPreUsesNewCorrection (int channels)
{
    using namespace hypha::live_compare;
    for (const bool firstPre : { false, true })
    {
        ChunkedPost chain (channels); chain.setDelay (512); chain.contentK = 512;
        auto& post = *chain.post;
        selectPreparedPair (chain, "C16 new-correction boundary pair");
        require (post.beginLiveBlind() == StartResult::started, "C16 new-correction trial starts");
        chain.until (400, [&] { return post.liveBlindStatus().stage == BlindStage::active; },
                     "C16 new-correction trial prepares");
        LiveTimingFixtureAccess::assignBlind (post, firstPre);
        const auto hear = [&] (int source, int expectedMask, bool fadeFromOldPre = false) {
            require (post.selectLiveBlind (source), "C16 selects an actual anonymous path");
            if (fadeFromOldPre)
            {
                chain.requireContentPosition = false; chain.chunk(); // the retiring old address still has its fade oracle
                chain.requireContentPosition = true;
            }
            chain.until (180, [&] {
                const auto trial = post.liveBlindStatus().trial;
                return trial.audible == source && trial.played == expectedMask;
            }, "C16 waits for current-position receipt and active source");
        };
        hear (2, 2); hear (1, 3);
        LiveTimingFixtureAccess::deferContentMonitorForTest (post);
        require (LiveTimingFixtureAccess::confirmAlignmentForTest (post, 1200), "C16 confirms the measured correction");
        chain.contentK += 1200; chain.requireContentPosition = true;
        // No audio callback between publication and this opposite SOURCE request.
        hear (2, 2, firstPre);
        const auto intermediate = post.liveBlindStatus();
        require (intermediate.trial.needsRelisten && !post.revealLiveBlind(),
                 "C16 either initial assignment has the same notice and cannot disclose after one side");
        if (!firstPre)
            require (post.liveCompareAlignFrames() == 1200, "first PRE after full POST uses the published address");
        hear (1, 3);
        require (post.liveCompareAlignFrames() == 1200 && post.revealLiveBlind(), "C16 either mapping reveals only after both new sides");
        chain.clean ("the first PRE and all stable audio preserve the real sample oracle");
        std::cout << "C16 correction-before-switch: firstPre=" << firstPre
                  << " firstNewMask=" << intermediate.trial.played << " finalMask=3 wrongPCM=0" << '\n';
    }
}
inline void blindClockProofPrecedesTheNotice (int channels)
{
    using namespace hypha::live_compare;
    for (const bool firstPre : { false, true })
    {
        ChunkedPost chain (channels);
        chain.setDelay (512); chain.contentK = 512 + 1200;
        auto& post = *chain.post;
        selectPreparedPair (chain, "select the synthetic pair for the new-clock proof");
        require (post.beginLiveBlind() == StartResult::started, "the new-clock trial starts");
        chain.until (400, [&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; },
                     "the new-clock trial prepares");
        const int preSource = firstPre ? 1 : 2, postSource = 3 - preSource;
        const int preBit = 1 << (preSource - 1);
        LiveTimingFixtureAccess::assignBlind (post, firstPre);
        require (post.selectLiveBlind (postSource), "ordinary POST starts");
        chain.run (80); LiveTimingFixtureAccess::deferContentMonitorForTest (post);
        require (LiveTimingFixtureAccess::confirmAlignmentForTest (post, 1200), "establish the original address");
        for (const int source : { preSource, postSource, preSource })
        {
            require (post.selectLiveBlind (source), "hear both sources at the original address");
            chain.run (40);
        }
        require (post.liveBlindStatus().trial.played == 3
                 && post.liveCompareStatus().preAudible && post.liveCompareAlignFrames() == 1200
                 && ! LiveTimingFixtureAccess::awaitingAlignmentListener (post), "normal proof earns credit without a new notice");
        auto& alignment = LiveTimingFixtureAccess::prepareAlignmentForTest (post);
        const auto context = LiveTimingFixtureAccess::alignmentContextForTest (post);
        const auto oldRevision = alignment.readiness.generation();
        // A new trial has no earned bits; the actual renderer was already settled on PRE.
        LiveTimingFixtureAccess::assignBlind (post, firstPre);
        require (post.selectLiveBlind (preSource), "same PCM path, new trial without credit");
        alignment.readiness.recheck();
        const auto clock = alignment.readiness.generation();
        require (clock != oldRevision && ! LiveTimingFixtureAccess::awaitingAlignmentListener (post),
                 "the new clock precedes the non-RT notice");
        // Complete the RT-facing estimate publication before the non-RT UI consumes it.
        // Its new address is not adopted while PRE is still audible at the old address.
        alignment.request (AlignValue { 2400 }, context, clock);
        chain.contentK = 512 + 2400;
        for (int n = 0; n < 12; ++n) chain.chunk (false);
        auto trial = post.liveBlindStatus().trial;
        require (trial.audible == preSource && (trial.played & preBit) == 0
                 && post.liveCompareAlignFrames() == 1200
                 && ! LiveTimingFixtureAccess::awaitingAlignmentListener (post),
                 "stable PRE at the old address before the notice never earns fresh credit");
        alignment.readiness.recheck(); // the real non-RT publication now owns the new revision
        const auto wasPending = alignment.readiness.pending(), spent = alignment.budgetSpent();
        const bool confirmed = LiveTimingFixtureAccess::confirmAlignmentForTest (post, 2400);
        const bool listenerNotice = LiveTimingFixtureAccess::awaitingAlignmentListener (post);
        if (!confirmed || !listenerNotice)
            std::cerr << "PT78 fixture notice channels=" << channels << " confirmed=" << confirmed
                      << " listenerNotice=" << listenerNotice << " beforePending=" << wasPending
                      << " spent=" << spent << " afterPending=" << alignment.readiness.pending()
                      << " rev=" << alignment.readiness.generation() << " applied=" << post.liveCompareAlignFrames()
                      << " requested=" << alignment.requestFor (context).frames << '\n';
        require (confirmed && listenerNotice, "the notice follows the address change");
        for (int n = 0; n < 12; ++n) chain.chunk (false);
        require ((post.liveBlindStatus().trial.played & preBit) == 0, "a notice cannot stand in for PRE proof");
        for (const int source : { postSource, preSource })
        {
            require (post.selectLiveBlind (source), "listen to both current paths");
            chain.run (40);
        }
        require (post.liveBlindStatus().trial.played == 3 && post.liveCompareAlignFrames() == 2400,
                 "the current address can earn credit");
        alignment.readiness.recheck();
        require (post.liveBlindStatus().trial.played == 3 && post.revealLiveBlind(),
                 "a renewed clock does not revoke earned REVEAL");
        chain.clean ("the clock/notice boundary does not change stable samples or fades");
    }
}
// BLIND, INV-LC28: an effect that reports no delay is added between PRE and POST while the listener
// stays on one source. Two agreeing windows settle the new position, but PRE's read position moves
// only while the listener is away from PRE: a listener who stays on PRE hears the earlier position.
// The label therefore stays, with the same words at the same chunks whichever source is PRE and
// whichever is selected, until the listener has heard both sources again; then the correction plays
// and the label ends, again at the same chunk for every assignment.
inline void blindTellsAddedDelayUntilApplied (int channels)
{
    using namespace hypha::live_compare;
    constexpr std::int64_t added = 12000;
    const auto tracks = hypha::tests::chain_music::render (1068544 - 250000, 1800000, { 12.0, 12.0, 240, -12.0 });
    struct Run { bool firstPre; int source; };
    const Run runs[] = { { true, 1 }, { false, 2 }, { true, 2 } }; // PRE under both assignments, then POST
    std::vector<int> told[3];
    for (int r = 0; r < 3; ++r)
    {
        const bool pre = (runs[r].source == 1) == runs[r].firstPre;
        ChunkedPost chain (channels);
        chain.music = &tracks;
        chain.setDelay (512);
        auto& post = *chain.post;
        selectPreparedPair (chain, "select the chain before the effect is added");
        require (post.beginLiveBlind() == StartResult::started, "BLIND starts");
        chain.until (400, [&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; }, "BLIND prepares");
        LiveTimingFixtureAccess::assignBlind (post, runs[r].firstPre);
        require (post.selectLiveBlind (runs[r].source), "select one anonymous source");
        chain.run (400);
        const auto label = [&] { const auto s = post.liveBlindStatus(); return (s.contentUnmeasured ? 1 : 0) + (s.contentUnapplied ? 2 : 0); };
        require (label() == 0 && post.liveCompareStatus().preAudible == pre, "the settled position plays without a label");
        chain.contentK = 512 + added;
        int firstTold = -1;
        for (int i = 0; i < 400; ++i) // 8.5 s on the same source
        {
            chain.chunk();
            post.serviceLiveBlind();
            told[r].push_back (label());
            if (firstTold < 0 && told[r].back() != 0) firstTold = i;
            require (post.liveCompareStatus().preAudible == pre, "the selected source keeps playing");
            require (firstTold < 0 || told[r].back() != 0 || (pre && post.liveCompareAlignFrames() == added),
                     "while the listener stays on one source the label stays: PRE may still play at the earlier position");
        }
        require (firstTold >= 0 && firstTold * 1024 <= 4 * 48000, "the added delay is told within four seconds");
        require (! pre || post.liveCompareAlignFrames() == 0, "BLIND does not move PRE under the listener");
        require (post.liveBlindStatus().contentUnapplied, "the settled delay is told as not applied yet, not as unmeasured");
        for (const int source : { 3 - runs[r].source, runs[r].source })
        {
            require (post.selectLiveBlind (source), "the listener switches sources");
            for (int i = 0; i < 40; ++i) { chain.chunk(); post.serviceLiveBlind(); told[r].push_back (label()); }
        }
        require (label() == 0, "after both sources were heard the label ends");
        require (! pre || (post.liveCompareStatus().preAudible && post.liveCompareAlignFrames() == added),
                 "PRE plays with the correction after the listener's switch");
        chain.clean ("every PRE sample in BLIND is at the address the renderer claims while the delay is found");
    }
    int differing = 0, shown = 0;
    for (size_t i = 0; i < told[0].size(); ++i)
    {
        differing += told[0][i] != told[1][i] || told[0][i] != told[2][i] ? 1 : 0;
        shown += told[0][i] != 0 ? 1 : 0;
    }
    std::printf ("BLIND delay added while playing: label shown in %d chunks, differing between the assignments in %d\n", shown, differing);
    require (shown > 0 && differing == 0, "every assignment and selection shows the same label at the same time");
}
}
