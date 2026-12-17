#pragma once
#include <algorithm>
#include <tuple>
#include <vector>
#include "AlignBlindAppliedTest.h"

namespace aax_analysis_product
{
// The normal processor, Real PRE/POST paths and the same anonymous commands for both assignments.
// One fixture tick is one 256-frame POST callback, not a UI timer or a coarse 1024-frame batch.
inline void mirroredBlindReceiptTiming (int channels)
{
    using namespace hypha::live_compare;
    using Point = std::tuple<int, juce::String, juce::String, juce::String, bool, bool, bool, bool>;
    constexpr int packet = ChunkedPost::postFrames, halfSecond = 24000, fade = 240;
    int failures = 0;
    for (const bool bounded : { true, false })
    for (const std::int64_t correction : { 0, 1200 })
    {
        std::vector<Point> traces[2];
        int acceptedAt[] { -1, -1 };
        int earliest[] { -1, -1 };
        for (const bool firstPre : { false, true })
        {
            ChunkedPost chain (channels);
            chain.setDelay (512);
            chain.contentK = 512 + correction;
            chain.postScale = 1.0f;
            // No valid content vote can replace the bounded receipt after the revision reset.
            if (bounded) chain.answerabilityTexture = ChunkedPost::AnswerabilityTexture::noise70;
            auto& post = *chain.post;
            selectPreparedPair (chain, "BLIND receipt parity pairs");
            require (post.beginLiveBlind() == StartResult::started, "BLIND receipt parity starts");
            chain.until (400, [&] { post.serviceLiveBlind(); return post.liveBlindStatus().stage == BlindStage::active; },
                         "BLIND receipt parity prepares actual gains");
            const int postSource = firstPre ? 2 : 1, preSource = 3 - postSource;
            auto& alignment = LiveTimingFixtureAccess::prepareAlignmentForTest (post);
            const auto choose = [&] (int source) { require (post.selectLiveBlind (source), "the requested anonymous source remains selectable"); };
            const auto blocks = [&] (int n) { for (int i = 0; i < n; ++i) chain.chunk (true, packet); };
            // Settle the same physical POST path before issuing the first mirrored command.
            LiveTimingFixtureAccess::assignBlind (post, firstPre);
            choose (postSource);
            blocks (96);
            require (alignment.readiness.clockK() == 512 && post.liveBlindStatus().trial.audible == postSource,
                     "the exact real clock and physical POST are established");
            LiveTimingFixtureAccess::deferContentMonitorForTest (post);
            require (LiveTimingFixtureAccess::confirmAlignmentForTest (post, correction), "same current checked position for both assignments");
            blocks (8);
            require (post.liveCompareAlignFrames() == correction && !alignment.readiness.pending(),
                     "the processor has consumed the checked position while PRE is silent");
            if (bounded)
            {
                // Supply the precise asynchronous message receipt only in this fixture, after
                // genuine K and address calibration. The processor still has to consume this
                // publication and prove actual PCM, then route the earned bits to the UI.
                // The one-second service itself remains covered by 297's genuine fallback cases.
                const auto clock = alignment.readiness.generation();
                const auto ctx = LiveTimingFixtureAccess::alignmentContextForTest (post);
                require (alignment.readiness.takeoverCheckedFor (clock) && alignment.pathProven()
                         && alignment.readiness.clockK() == 512, "the test receipt belongs to the real current clock");
                alignment.request (AlignValue { correction }, ctx, clock, false, HearingAnswer::bounded);
                for (int i = 0; i < 8; ++i) chain.chunk (false, packet);
                require (!alignment.readiness.pending() && alignment.readiness.generation() == clock
                         && post.liveCompareAlignFrames() == correction,
                         "the processor reads the controlled bounded path at the exact current address");
                LiveTimingFixtureAccess::deferContentMonitorForTest (post);
            }
            else
            {
                // If a freshly confirmed 1200-frame correction was announced, clear it by
                // real listening, not by editing either the notice or its hearing receipts.
                for (const int source : { preSource, postSource, preSource, postSource })
                { choose (source); blocks (128); }
                const auto state = post.liveBlindStatus();
                require (!state.contentUnmeasured && !state.contentNotRemeasured && !state.contentUnapplied,
                         "the checked track starts without an uncertainty or unplayed-address notice");
            }
            LiveTimingFixtureAccess::assignBlind (post, firstPre);
            if (!bounded && correction == 0)
            {
                // A checked, stationary clock must keep the normal fast path. Exactly the
                // current fade's callback may be lost; 0.5 seconds per selection is plenty.
                for (int source : { 1, 2 })
                {
                    choose (source);
                    blocks (1);
                    const auto bit = 1 << (source - 1);
                    require ((post.liveBlindStatus().trial.played & bit) == 0,
                             "the same checked fade applies to PRE and POST");
                    blocks (1);
                    require (post.liveBlindStatus().trial.audible == source
                             && (post.liveBlindStatus().trial.played & bit) != 0,
                             "confirmed audio earns its bit just after the existing fade");
                    blocks ((halfSecond + packet - 1) / packet - 2);
                }
                const auto steady = post.liveBlindStatus();
                const auto screen = hypha::live_blind_ui::screenFor (steady, true, post.liveCompareStatus().postActual, false);
                require (screen.revealEnabled && screen.trialNotice.isEmpty() && post.revealLiveBlind(),
                         "both checked half-seconds allow ordinary REVEAL without an uncertainty notice");
                require (post.liveBlindStatus().trial.firstPre == firstPre, "ordinary REVEAL identifies only the true assignment");
                choose (postSource); blocks (8); // same physical initial state for the interrupted comparison
                LiveTimingFixtureAccess::assignBlind (post, firstPre);
            }
            bool playing = true, resumed = false, wasEscapable = false;
            int index = 0, lastPlayed = 0, actualFrames = 0, boundedActualFrames = 0;
            using Scope = std::tuple<std::uint64_t, std::uint64_t, std::uint64_t>;
            Scope previousBounded {};
            const char* phase = "controlled-before-stop";
            const auto sample = [&] (int source) {
               #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
                const auto before = LiveTimingFixtureAccess::alignmentHearingForTest (post);
               #endif
                blocks (1); ++index;
                const auto state = post.liveBlindStatus();
                require (!state.trial.revealed && !state.trial.firstPre, "preview never exposes the real assignment");
                require ((state.trial.played & lastPlayed) == lastPlayed, "a break does not take away an earned bit");
                const auto currentlyAudible = playing && state.trial.audible == source;
                actualFrames = currentlyAudible ? actualFrames + packet : 0;
               #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
                const auto e = LiveTimingFixtureAccess::answerEvidenceForTest (post);
                const auto clockNow = alignment.readiness.generation();
                const Scope scope { e.command, e.clock, e.generation };
                const bool current = (e.generation & 1u) == 0 && e.generation == e.hearingNow
                    && e.clock != 0 && e.clock == clockNow && e.fade == fade
                    && e.command == LiveTimingFixtureAccess::alignmentHearingCommandForTest (post);
                if (currentlyAudible && current && e.bounded)
                    boundedActualFrames = previousBounded == scope ? boundedActualFrames + packet : packet;
                else
                    boundedActualFrames = 0;
                previousBounded = boundedActualFrames > 0 ? scope : Scope {};
               #endif
                if (const auto newBits = state.trial.played & ~lastPlayed; newBits != 0)
                {
                    if (earliest[firstPre] < 0) earliest[firstPre] = index;
                   #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
                    const auto checked = LiveTimingFixtureAccess::alignmentHearingForTest (post);
                    const auto framesFor = [source] (const auto& fact) { return source == 1 ? fact.first : fact.second; };
                    const bool sameClockAndGeneration = before.valid
                        && before.clockRevision == e.clock && before.generation == e.generation;
                    const auto alreadyHeard = sameClockAndGeneration ? framesFor (before) : 0u;
                    const bool actualChecked = checked.valid && checked.command == e.command
                        && checked.clockRevision == e.clock && checked.generation == e.generation
                        && framesFor (checked) == alreadyHeard + packet && !alignment.readiness.pending();
                    // The initial controlled bounded window cannot substitute checked proof.
                    // After stop the real path may genuinely be checked; only an independently
                    // increased hearing receipt for this exact scope allows its usual fast answer.
                    const bool proved = e.bounded
                        ? (boundedActualFrames >= halfSecond && e.frames >= halfSecond)
                        : ((!bounded || resumed) && actualChecked);
                    if (!(currentlyAudible && current && newBits == (1 << (source - 1)) && proved))
                    {
                        std::cerr << "Blind receipt parity unproved credit phase=" << phase << " callback=" << index
                                  << " channels=" << channels << " mirrored=" << firstPre << " correction=" << correction
                                  << " source=" << source << " played=" << state.trial.played
                                  << " audible=" << state.trial.audible << " actualFrames=" << actualFrames
                                  << " answerBounded=" << e.bounded << " answerFrames=" << e.frames
                                  << " boundedActualFrames=" << boundedActualFrames << " fadeFrames=" << e.fade
                                  << " answerClock=" << e.clock << " answerGeneration=" << e.generation
                                  << " current=" << current << " actualChecked=" << actualChecked
                                  << " checkedFrames=" << alreadyHeard << "->" << framesFor (checked) << '\n';
                        ++failures;
                    }
                   #else
                    require (false, "the synthetic clock fixture must provide exact read-only hearing evidence");
                   #endif
                }
                lastPlayed = state.trial.played;
                const auto postGain = post.liveCompareStatus().postActual;
                const auto repeating = post.liveContentTimingObservation().verifySamples;
                const auto preview = hypha::live_blind_ui::screenFor (state, playing, postGain, repeating);
                // Also exercise the exact conditional ALIGN OFF projection at this receipt, even if
                // this fixture's stable path makes prolonged ambiguous guidance unnecessary.
                auto ambiguous = state;
                ambiguous.prolongedWait = true;
                ambiguous.observation = RecoveryReason::contentAmbiguous;
                ambiguous.reason = RecoveryReason::none;
                const auto withAlignOff = hypha::live_blind_ui::screenFor (ambiguous, playing, postGain, repeating);
                wasEscapable = wasEscapable || withAlignOff.alignOffShown;
                const bool accepted = acceptedAt[firstPre] < 0
                    && post.acceptLiveBlindPreference (1, state.generation, state.trial.epoch).has_value();
                if (accepted) acceptedAt[firstPre] = index;
                traces[firstPre].emplace_back (state.trial.played, preview.unguidedInstruction,
                    preview.detail, preview.trialNotice, preview.revealEnabled, preview.alignOffShown,
                    withAlignOff.alignOffShown, accepted);
            };
            const auto listen = [&] (int source, int n) {
                choose (source); actualFrames = 0;
                for (int i = 0; i < n; ++i) sample (source);
            };
            listen (1, 45); // switch before the half-second budget
            listen (2, 45);
            phase = "stopped";
            playing = false; chain.setPlaying (false); actualFrames = 0;
            for (int i = 0; i < 8; ++i) sample (2);
            phase = "resumed-same-command";
            playing = true; resumed = true; chain.setPlaying (true);
            // The interruption cannot contribute stable samples. Checked and bounded are both
            // asserted on the controlled, already qualified initial packets above. Re-entry is
            // allowed to take its real service/clock path, with the same schedule on both sides.
            for (int i = 0; i < 320; ++i) sample (2); // resume the same command; stopping itself must discard partial credit
            phase = "resumed-new-command";
            listen (1, 144);
            alignment.readiness.recheck();
            const auto done = post.liveBlindStatus();
            require (wasEscapable, "the prolonged ALIGN OFF control was actually observed before readiness");
            require (acceptedAt[firstPre] >= 0 && done.trial.played == 3,
                     "both actual sources eventually enable an explicit preference");
            require (post.revealLiveBlindPreference (done.generation, done.trial.epoch),
                     "once both are earned, REVEAL remains available after stop/resume");
            require (post.liveBlindStatus().trial.firstPre == firstPre && post.liveBlindStatus().trial.revealed,
                     "only REVEAL exposes the real assignment");
            chain.clean ("receipt parity keeps the same stable PRE, POST and fade sample oracle");

        }
        const auto& one = traces[0]; const auto& other = traces[1];
        if (one != other)
        {
            const auto difference = std::mismatch (one.begin(), one.end(), other.begin(), other.end());
            const auto index = static_cast<int> (difference.first - one.begin()) + 1;
            std::cerr << "Blind receipt parity channels=" << channels << " bounded=" << bounded << " correction=" << correction
                      << " firstMismatch=" << index << " firstBit=" << earliest[0] << ',' << earliest[1]
                      << " accept=" << acceptedAt[0] << ',' << acceptedAt[1] << '\n';
            ++failures;
        }
    }
    require (failures == 0, "anonymous assignments expose the same per-callback receipt, text, ALIGN OFF, answer and REVEAL readiness");
}
} // namespace aax_analysis_product
