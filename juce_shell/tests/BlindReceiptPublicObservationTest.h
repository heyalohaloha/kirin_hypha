#pragma once
#include <algorithm>
#include <tuple>
#include <vector>
#include "AlignBlindAppliedTest.h"

namespace aax_analysis_product
{
// The normal processor, Real PRE/POST paths and the same anonymous commands for both assignments.
// One fixture tick is one 256-frame POST callback, not a UI timer or a coarse 1024-frame batch.
inline void mirroredPublicBlindReceiptTiming (int channels)
{
    using namespace hypha::live_compare;
    using Point = std::tuple<int, juce::String, juce::String, juce::String, bool, bool, bool, bool>;
    constexpr int packet = ChunkedPost::postFrames, halfSecond = 24000;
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
            bool playing = true, controlledBoundedWindow = bounded, wasEscapable = false, accumulatedEarly = false;
            int index = 0, lastPlayed = 0, actualFrames = 0;
            const auto sample = [&] (int source) {
                blocks (1); ++index;
                const auto state = post.liveBlindStatus();
                require (!state.trial.revealed && !state.trial.firstPre, "preview never exposes the real assignment");
                const auto currentlyAudible = playing && state.trial.audible == source;
                actualFrames = currentlyAudible ? actualFrames + packet : 0;
                if ((state.trial.played & ~lastPlayed) != 0)
                {
                    if (earliest[firstPre] < 0) earliest[firstPre] = index;
                    accumulatedEarly = accumulatedEarly || (controlledBoundedWindow && actualFrames < halfSecond);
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
            controlledBoundedWindow = false; // Real re-entry may earn checked (not bounded) proof.
            playing = false; chain.setPlaying (false); actualFrames = 0;
            for (int i = 0; i < 8; ++i) sample (2);
            playing = true; chain.setPlaying (true);
            // The interruption cannot contribute stable samples. Checked and bounded are both
            // asserted on the controlled, already qualified initial packets above. Re-entry is
            // allowed to take its real service/clock path, with the same schedule on both sides.
            for (int i = 0; i < 320; ++i) sample (2); // resume the same command; stopping itself must discard partial credit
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
            if (accumulatedEarly)
            {
                std::cerr << "Public BLIND receipt parity bounded credited below half a second, channels=" << channels
                          << " correction=" << correction << " mirrored=" << firstPre << '\n';
                ++failures;
            }
        }
        const auto& one = traces[0]; const auto& other = traces[1];
        if (one != other)
        {
            const auto difference = std::mismatch (one.begin(), one.end(), other.begin(), other.end());
            const auto index = static_cast<int> (difference.first - one.begin()) + 1;
            std::cerr << "Public BLIND receipt parity channels=" << channels << " bounded=" << bounded << " correction=" << correction
                      << " firstMismatch=" << index << " firstBit=" << earliest[0] << ',' << earliest[1]
                      << " accept=" << acceptedAt[0] << ',' << acceptedAt[1] << '\n';
            ++failures;
        }
    }
    require (failures == 0, "anonymous assignments expose the same per-callback receipt, text, ALIGN OFF, answer and REVEAL readiness");
}
} // namespace aax_analysis_product
