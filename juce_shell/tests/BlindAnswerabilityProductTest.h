#pragma once
#include "AaxChunkProductFixture.h"
#include "../src/live_compare/LiveCompareCalibration.h"

namespace aax_analysis_product
{
inline void blindAnswerabilityAtUncertainClock (int channels, int row, bool automatic = true)
{
    using namespace hypha::live_compare;
    // Run both assignments even if one fails. Output is synthetic; compare the old/new receipt
    // line with the same PCM oracle, not only the return code or a notice in isolation.
    int failures = 0;
    juce::String firstNotice[2];
    for (const bool quiet : { false, true })
    for (const bool firstPre : { false, true })
    {
        ChunkedPost chain (channels);
        chain.answerabilityTexture = quiet ? ChunkedPost::AnswerabilityTexture::noise70
                                            : ChunkedPost::AnswerabilityTexture::tone1000;
        chain.setDelay (0);
        chain.contentK = 0;
        auto& post = *chain.post;
        if (!automatic) post.setLiveCompareAutoAlign (false);
        const int preSource = firstPre ? 1 : 2, postSource = 3 - preSource;
        const int chunk = row == 3 ? ChunkedPost::postFrames : ChunkedPost::chunkFrames;
        constexpr int oneSecond = 48000;
        const auto chunksFor = [chunk] (int frames) { return (frames + chunk - 1) / chunk; };
        constexpr auto halfSecond = oneSecond / 2;
        const auto recoveryChunks = chunksFor (oneSecond + halfSecond) + 1; // existing row 2 proven-K limit
        // Allow a half-second of actual listening per newly earned source, one service packet
        // and the existing fade. Divide down so a final packet cannot buy extra sample time.
        const auto rapidRecoveryFrames = oneSecond + chunk + 2 * halfSecond + ChunkedPost::fadeFrames;
        const auto rapidRecoveryChunks = rapidRecoveryFrames / chunk;
        const auto status = [&] { return post.liveBlindStatus(); };
        const auto notice = [&] { // same content proof argument as PluginEditorLiveBlind
            const auto screen = hypha::live_blind_ui::screenFor (
                status(), true, post.liveCompareStatus().postActual, post.liveContentTimingObservation().verifySamples);
            return screen.trialNotice;
        };
        const auto uncertain = [&] {
            const auto s = status(); return s.contentUnmeasured || s.contentNotRemeasured || s.contentUnapplied;
        };
        const auto& clock = LiveTimingFixtureAccess::prepareAlignmentForTest (post).readiness;
        const auto choose = [&] (int source) { require (post.selectLiveBlind (source), "the anonymous choice stays selectable"); };
        const auto tick = [&] {
            chain.chunk (true, chunk);
            require (status().stage == BlindStage::active && !status().trial.invalidated, "the comparison stays alive");
        };
        const auto listen = [&] (int n) { for (int i = 0; i < n; ++i) tick(); };
        bool answered = false, answeredDuringMotion = false, revealed = false;
        std::int64_t recoveredFrames = -1, firstBitFrames[2] { -1, -1 };
        std::int64_t recoveryKFrame = -1;
        int changes = 0, provedChanges = 0;
        bool sawUncertain = false, sawRepeated = false, rapidCredit = false;
        bool rapidBounded = false, rapidSameClock = false, rapidAtExpectedK = false, recoveryPostHeard = false;
        int rapidStep = -1;
        std::int64_t rapidFrame = -1, rapidAge = -1, movingPostFrame = -1, movingBothFrame = -1, recoveryPostFrame = -1;
        bool uniqueAtRelisten = false, answerSawUncertain = false;
        juce::String observed, firstUncertain, resultNote;
        const auto watch = [&] {
            const auto label = notice();
            if (observed.isEmpty()) observed = label;
            if (uncertain())
            {
                sawUncertain = sawUncertain || label.isNotEmpty();
                if (firstUncertain.isEmpty()) firstUncertain = label;
            }
            if (post.liveContentTimingObservation().verifySamples)
                sawRepeated = sawRepeated || label.contains ("Repeated audio: position checked each time");
        };
        const auto answer = [&] {
            const auto trial = status();
            require (!trial.trial.revealed && !trial.trial.firstPre,
                     "unrevealed status never contains the synthetic secret assignment");
            require (trial.trial.played == 3, "both blocked/real audibility facts remain distinct from the two earned bits");
            answerSawUncertain = uncertain() && notice().isNotEmpty();
            answered = post.acceptLiveBlindPreference (1, trial.generation, trial.trial.epoch).has_value();
            require (answered, "explicit preference answer is accepted via the product processor");
            revealed = post.revealLiveBlindPreference (trial.generation, trial.trial.epoch);
            require (revealed && status().trial.revealed && status().trial.firstPre == firstPre,
                     "REVEAL displays only the real assignment, after the answer");
            resultNote = hypha::live_blind_ui::resultNote (status());
        };
        const auto recoverRapid = [&] {
            const auto from = chain.engine;
            choose (postSource);
            int i = 0;
            for (; i < rapidRecoveryChunks; )
            {
                tick(); ++i; watch();
                const auto s = status().trial;
                if (s.audible == postSource && (s.played & (1 << (postSource - 1))) != 0)
                {
                    recoveryPostHeard = true; recoveryPostFrame = chain.engine - from; break;
                }
            }
            require (recoveryPostHeard, "POST earns its own actual bit after the rapid reports");
            choose (preSource);
            for (; i < rapidRecoveryChunks; ++i)
            {
                tick(); watch();
                const auto s = status().trial;
                if (recoveredFrames < 0 && s.played == 3 && s.audible == preSource)
                    recoveredFrames = chain.engine - from;
            }
            require (recoveredFrames >= 0 && recoveredFrames <= rapidRecoveryFrames,
                     "both recover within 1s + one service + two actual half-seconds + fade");
        };
        const auto recoverSingle = [&] (std::uint64_t beforeClock) {
            const auto from = chain.engine;
            // Bound the real AAX host's report acquisition independently from the hearing allowance.
            constexpr auto maxKPackets = CalibrationProfile{}.streak + 2;
            for (int i = 0; i < maxKPackets && recoveryKFrame < 0; ++i)
            {
                tick(); watch();
                if (clock.generation() != beforeClock && clock.clockK() == 4096)
                {
                    recoveryKFrame = chain.engine - from; ++provedChanges;
                }
            }
            require (recoveryKFrame >= 0, "the real AAX host reports confirm K=4096 within the calibration bound");
            const auto confirmedClock = clock.generation();
            const auto checkClock = [&] {
                require (clock.generation() == confirmedClock && clock.clockK() == 4096,
                         "the single confirmed K stays fixed through listening");
            };
            const auto reject = [&] {
                const auto trial = status();
                require (trial.trial.played != 3 && !post.revealLiveBlind()
                         && !post.acceptLiveBlindPreference (1, trial.generation, trial.trial.epoch),
                         "neither old POST nor one new source can answer or reveal");
            };
            reject();
            choose (preSource); // opposite of the only side actually heard before K moved
            int i = 0;
            const auto preBit = 1 << (preSource - 1);
            for (; i < recoveryChunks; )
            {
                tick(); ++i; checkClock(); watch();
                const auto s = status().trial;
                if (s.audible == preSource && s.played == preBit) break;
            }
            require (status().trial.audible == preSource && status().trial.played == preBit,
                     "PRE earns the first actual new bit within the original content/listening allowance");
            reject();
            choose (postSource);
            // POST now needs its own half-second at the new K; no extra content budget is allowed.
            const auto bothLimit = recoveryChunks + chunksFor (halfSecond + ChunkedPost::fadeFrames);
            for (; i < bothLimit; )
            {
                tick(); ++i; checkClock(); watch();
                const auto s = status().trial;
                if (s.audible == postSource && s.played == 3)
                {
                    recoveryPostHeard = true; recoveryPostFrame = recoveredFrames = chain.engine - from; break;
                }
            }
            require (recoveryPostHeard, "actual POST at the fixed new K supplies the second bit within the shared budget");
        };

        try
        {
            if (row == 3)
            {
                bool paired = false;
                for (int i = 0; i < 800 && !paired; ++i)
                {
                    chain.chunk (true, chunk);
                    paired = post.setPairCandidate (chain.pre->instanceId(), {});
                }
                require (paired, "select real linear timing pair");
            }
            else selectPreparedPair (chain, "select the paired synthetic audio");
            require (post.beginLiveBlind() == StartResult::started, "BLIND starts through the product entry");
            for (int i = 0; i < 400 * ChunkedPost::chunkFrames / chunk; ++i)
            {
                post.serviceLiveBlind();
                if (status().stage == BlindStage::active) break;
                chain.chunk (true, chunk);
            }
            require (status().stage == BlindStage::active,
                     "BLIND prepares without an invented gain or an overridden match threshold");
            LiveTimingFixtureAccess::assignBlind (post, firstPre);
            if (row == 1)
            {
                for (const int source : { 1, 2 })
                {
                    choose (source);
                    const auto from = chain.engine;
                    for (int i = 0; i < chunksFor (3 * oneSecond); ++i)
                    {
                        tick();
                        if (firstBitFrames[source - 1] < 0 && status().trial.audible == source
                            && (status().trial.played & (1 << (source - 1))) != 0)
                            firstBitFrames[source - 1] = chain.engine - from;
                    }
                    require (firstBitFrames[source - 1] >= 0, "three seconds earns the audibly selected source");
                }
                answer();
            }
            else if (row == 2 || row == 3)
            {
                const auto revision = LiveTimingFixtureAccess::alignRevision (post);
                if (row == 2)
                {
                    choose (postSource);
                    // Earn an actual old POST bit before changing K. Quiet material needs the
                    // one-second check, one service packet and its own half-second first.
                    const auto oldPostBit = 1 << (postSource - 1);
                    const auto oldListenFrames = oneSecond + chunk + halfSecond;
                    for (int i = 0; i < (quiet ? oldListenFrames / chunk : 8); ++i)
                    {
                        tick();
                        if (!quiet) continue; // retain the original checked-tone control
                        const auto heard = status().trial;
                        if (heard.audible == postSource && (heard.played & oldPostBit) != 0) break;
                    }
                    const auto beforeClock = clock.generation();
                    const auto before = status().trial;
                    require (beforeClock != 0 && clock.clockK() == 0, "the prior AAX K=0 is real");
                    require (before.audible == postSource && (before.played & (1 << (postSource - 1))) != 0,
                             "the selected POST actually sounded and earned its old-position bit before the move");
                    chain.setDelay (4096); ++changes;
                    recoverSingle (beforeClock);
                }
                else
                {
                    choose (preSource);
                    const auto original = status().trial.played;
                    int sent = 0;
                    auto clockFrame = chain.engine;
                    for (int i = 0; i < 20; ++i)
                    {
                        const auto k = i % 2 == 0 ? 4096 : 0;
                        const auto previousRevision = clock.generation();
                        chain.setDelay (k); ++changes;
                        const auto upto = chunksFor ((i + 1) * oneSecond / 10);
                        for (; sent < upto; ++sent)
                        {
                            const auto beforeClock = clock.generation();
                            tick(); watch();
                            if (clock.generation() != beforeClock) clockFrame = chain.engine;
                            const auto s = status().trial;
                            if (!rapidCredit && (s.played & ~original) != 0)
                            {
                                rapidCredit = true;
                                rapidStep = i; rapidFrame = chain.engine; rapidAge = chain.engine - clockFrame;
                                rapidBounded = s.timingNotRelistened;
                                rapidAtExpectedK = clock.clockK() == k;
                                rapidSameClock = clock.generation() == beforeClock;
                            }
                        }
                        if (clock.generation() != previousRevision && clock.clockK() == k) ++provedChanges;
                    }
                    recoverRapid();
                    require (provedChanges == 20, "all twenty 100ms reports moved real, calibrated K");
                    require (!rapidCredit, "rapid clocks grant no fresh played bit");
                }
                require (LiveTimingFixtureAccess::alignRevision (post) != revision, "host K genuinely restarted the renderer revision");
                answer();
                require (sawUncertain || (!quiet && sawRepeated), "unconfirmed K is labelled; only actual repeat-block checks can replace that label");
            }
            else if (row == 4)
            {
                int sent = 0;
                const auto motionStart = chain.engine;
                bool listeningPre = false;
                choose (postSource);
                for (int i = 0; i < 12; ++i)
                {
                    const auto k = i % 2 == 0 ? 4096 : 0;
                    const auto previousRevision = clock.generation();
                    chain.setDelay (k); ++changes;
                    // K always moves on the same 1 s cadence. Keep each selection until it actually
                    // earns its bit, not until an arbitrary wall of packets has passed.
                    const auto upto = chunksFor ((i + 1) * oneSecond);
                    for (; sent < upto; ++sent)
                    {
                        tick();
                        watch();
                        const auto s = status().trial;
                        if (!listeningPre && clock.generation() != previousRevision && s.audible == postSource
                            && (s.played & (1 << (postSource - 1))) != 0)
                        {
                            movingPostFrame = chain.engine - motionStart;
                            listeningPre = true;
                            choose (preSource);
                        }
                        // A report sent is not a proved clock step. ALIGN OFF can earn both
                        // sources before the second report has reached the calibrated clock.
                        else if (!answered && provedChanges >= 1 && s.played == 3
                                 && clock.generation() != previousRevision && clock.clockK() == k)
                        {
                            movingBothFrame = chain.engine - motionStart;
                            if (!automatic)
                                require (s.answerPosition.moving && notice().contains (hypha::live_compare_ui::unmeasuredNotice()),
                                         "with auto-alignment off, the old uncertainty text is visible before an allowed answer");
                            answer();
                            answeredDuringMotion = true;
                        }
                    }
                    if (clock.generation() != previousRevision && clock.clockK() == k) ++provedChanges;
                    if (i == 1)
                        require (provedChanges == 2, "moving-clock answer requires two distinct proved K steps: 4096 then 0");
                }
                require (provedChanges == 12, "each ongoing report reached the product's real K");
                require (chain.answerabilityPreFrames > 0, "PRE actually sounded during K motion; POST cannot earn its bit");
                require (answeredDuringMotion && status().trial.revealed, "ongoing K motion must not make the real answer and REVEAL unavailable");
                require (sawUncertain || (!quiet && sawRepeated), "continued uncertainty or verified repeat-block status is visible");
            }
            else if (row == 5)
            {
                for (const int source : { 1, 2 }) { choose (source); listen (chunksFor (3 * oneSecond)); }
                const auto earned = status().trial.played;
                require (earned == 3, "earn both bits before changing the clock");
                choose (postSource);
                const auto beforeFirstClock = clock.generation();
                chain.setDelay (4096); ++changes;
                for (int i = 0; i < recoveryChunks && !sawUncertain && !sawRepeated; ++i)
                {
                    tick();
                    if (clock.generation() != beforeFirstClock && clock.clockK() == 4096) watch();
                }
                require (clock.generation() != beforeFirstClock && clock.clockK() == 4096,
                         "the first real clock move reaches 4096 before relying on a label");
                ++provedChanges;
                const auto rejectOldDecision = [&] {
                    const auto trial = status();
                    require (trial.trial.played != 3 && !post.revealLiveBlind()
                             && !post.acceptLiveBlindPreference (1, trial.generation, trial.trial.epoch),
                             "C16 old or one-sided current receipts grant neither answer nor REVEAL");
                };
                require (sawUncertain || (!quiet && sawRepeated), "unconfirmed content or checked repetition stays visible");
                rejectOldDecision(); // no source was selected after the new K became valid
                choose (preSource); // the opposite of the choice made before the move
                if (quiet) {
                    listen (chunksFor (oneSecond / 4));
                    require (status().trial.played == 0, "C16 quiet bounded hearing cannot earn half a second in a quarter");
                }
                listen (chunksFor (3 * oneSecond));
                require (status().trial.played == (1 << (preSource - 1)),
                         "C16 only one current source has earned real audio credit");
                rejectOldDecision();
                choose (postSource);
                listen (chunksFor (3 * oneSecond));
                answer(); // two current-source receipts, even when content cannot be remeasured
                chain.answerabilityBroadFrom = chain.unwritten(); // no rewrite of already published PRE samples
                chain.setDelay (0); ++changes;
                const auto afterSwitchClock = clock.generation();
                for (int i = 0; i < chunksFor (3 * oneSecond) && !uniqueAtRelisten; ++i)
                {
                    tick();
                    const auto step = post.liveContentTimingObservation();
                    if (!step.settled || step.verifySamples || clock.generation() == afterSwitchClock || clock.clockK() != 0) continue;
                    const auto estimate = post.measureLiveCompareOffset();
                    uniqueAtRelisten = estimate.windowReady && !estimate.verifySamples && offsetCanVote (estimate)
                        && estimate.alignRevision == clock.generation();
                }
                require (uniqueAtRelisten, "the real service and a unique broadband window prove this clock before re-listening");
                ++provedChanges;
                for (const int source : { postSource, preSource }) { choose (source); listen (chunksFor (3 * oneSecond)); }
                require (notice().isEmpty() && status().trial.revealed, "confirmed position and both heard remove the label, not the result");
            }
            else throw std::runtime_error ("unknown answerability scenario");
            chain.clean ("every rendered frame keeps the established POST bit and PRE/fade sample oracle");
            if (row == 4 && quiet)
                require (answerSawUncertain && resultNote.contains ("Heard before re-listening at the confirmed timing"),
                         "bounded fallback is visible at the answer and disclosed in RESULT, independently from POST substitution");
            if (firstUncertain.isNotEmpty()) observed = firstUncertain;
            if (firstPre)
                require (observed == firstNotice[quiet], "visible timing words do not disclose the assignment");
            else
                firstNotice[quiet] = observed;
        }
        catch (const std::exception& e)
        {
            ++failures;
            std::cerr << "Blind answerability first failure row " << row << ": " << e.what() << '\n';
        }
        const auto end = status();
        const auto proof = LiveTimingFixtureAccess::alignmentHearingForTest (post);
        const auto answerGate = LiveTimingFixtureAccess::answerEvidenceForTest (post);
        std::cout << "Blind answerability row=" << row << " layout=" << channels << " quiet=" << quiet << " automatic=" << automatic
                  << " syntheticAssignment=" << firstPre << " stage=" << static_cast<int> (end.stage)
                  << " played=" << end.trial.played << " audible=" << end.trial.audible
                  << " answered=" << answered << " revealed=" << revealed << " Kchanges=" << changes
                  << " provedChanges=" << provedChanges << " actualPreFrames=" << chain.answerabilityPreFrames
                  << " relistenStart=" << answerGate.relistenStart << " creditClock=" << answerGate.clock
                  << " creditGeneration=" << answerGate.generation << "/" << answerGate.hearingNow
                  << " rapidCredit=" << rapidCredit << " rapidStep=" << rapidStep << " rapidFrame=" << rapidFrame
                  << " rapidBounded=" << rapidBounded << " rapidAgeFrames=" << rapidAge
                  << " rapidSameClock=" << rapidSameClock << " rapidAtExpectedK=" << rapidAtExpectedK
                  << " recoverPostHeard=" << recoveryPostHeard << " recoverPostFrame=" << recoveryPostFrame
                  << " movingPostFrame=" << movingPostFrame
                  << " movingBothFrame=" << movingBothFrame << " uniqueAtRelisten=" << uniqueAtRelisten
                  << " answerSawUncertain=" << answerSawUncertain << " sawUncertain=" << sawUncertain << " repeatedCheck=" << sawRepeated
                  << " recoverFrames=" << recoveredFrames << " recoveryKFrame=" << recoveryKFrame
                  << " recoveryFromKFrames=" << (recoveryKFrame >= 0 && recoveredFrames >= 0 ? recoveredFrames - recoveryKFrame : -1)
                  << " oldActuatorEnvelope=" << (row == 2 && recoveredFrames >= 0 && recoveredFrames <= recoveryChunks * chunk)
                  << " firstBitFrames=" << firstBitFrames[0] << ',' << firstBitFrames[1]
                  << " notice=" << observed.isNotEmpty()
                  << " resultNote=" << resultNote.isNotEmpty() << " resultRelisten=" << resultNote.contains ("Heard before re-listening at the confirmed timing")
                  << " proofValid=" << proof.valid << " proofClock=" << proof.clockRevision
                  << " currentClock=" << LiveTimingFixtureAccess::alignRevision (post)
                  << " proofCounts=" << proof.first << ',' << proof.second
                  << " wrongPCMFrames=" << chain.wrongFrames << '\n';
    }
    require (failures == 0, "Blind answerability and existing audio contract");
}
}
