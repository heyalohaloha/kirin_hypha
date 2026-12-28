#include "BlindPreferenceSessionTest.h"
#include "../../src/live_compare/LiveBlindReaperDelay.h"
#include "../../src/live_compare/LiveBlindSession.h"
#include "../../src/live_compare/LiveCompareRecovery.h"
#include "../../src/HyphaLiveCompareRecoveryText.h"
#include <cstdlib>
#include <iostream>

static void require (bool value, const char* message)
{
    if (! value) { std::cerr << message << '\n'; std::exit (1); }
}

int main()
{
    runBlindPreferenceSessionTests();
    {
        hypha::live_compare::BlindView trial;
        require (!trial.acceptsGuessAt ({}), "no remembered answer from an inactive trial");
        trial.active = true;
        require (trial.acceptsGuessAt ({}), "coherent live position remains usable");
        trial.invalidated = true;
        require (!trial.acceptsGuessAt ({}), "invalidated trial cannot retain the previous answer");
    }
    // C16 REAPER: a certified PDC change after a fresh trial can happen without a
    // replacement K. The old answer must be fenced even in that exact condition.
    for (bool firstPre : { false, true })
    {
        using namespace hypha::live_compare;
        BlindSession trial;
        BlindReaperDelay delay;
        trial.start (firstPre);
        const auto epoch = trial.command().epoch();
        const auto position = [&] { return BlindAnswerPosition { 42, delay.correction (0) }; };
        const auto hear = [&] (int source)
        {
            require (trial.select (source, position()), "select on current host delay receipt");
            for (int i = 0; i < 3; ++i)
                trial.observeAnswer (trial.command(), true, true, false, 0, 42, 256, 240, 24000, position());
        };
        require (!delay.observe (epoch, true, 0), "fresh trial captures zero as a real delay");
        hear (1); hear (2);
        require (trial.view (position()).played == 3, "fixture has two old receipts");
        require (!delay.observe (epoch, false, 479) && trial.view (position()).played == 3,
                 "missing token is not a trusted delay change");
        require (delay.observe (epoch, true, 479), "certified delay change with same K");
        require (!trial.reveal (position()) && trial.view (position()).needsRelisten,
                 "changed PDC revokes both old credits before a replacement K");
        require (!delay.observe (epoch, true, 479), "same delay does not renew the fence");
        hear (1);
        require (!trial.reveal (position()), "one new receipt cannot reveal either mirror assignment");
        hear (2);
        require (trial.reveal (position()), "both fresh receipts permit reveal");
        require (!delay.observe (epoch + 1, true, 0), "a fresh trial establishes its own baseline");
    }

    using namespace hypha::live_compare;
    // C16: a proved disagreement can invalidate authority before a replacement K is known.
    for (const auto firstPre : { false, true })
    {
        BlindSession trial;
        trial.start (firstPre);
        for (const auto label : { 1, 2 })
        {
            require (trial.select (label), "select old source for disagreement regression");
            trial.observe (trial.command(), true);
        }
        const auto round = trial.command().epoch();
        const BlindAnswerPosition unresolved { 0, 0, true };
        require (trial.view().played == 3 && !trial.reveal (unresolved)
                 && !trial.acceptPreference (1, round, unresolved),
                 "clock disagreement blocks old two-side proof before a replacement K");
        require (trial.acceptPreference (1, round).has_value(), "same-K reproof restores previous receipts");
        require (!trial.revealPreference (round, unresolved) && trial.revealPreference (round),
                 "partial preference disclosure waits for reproof too");
    }
    for (const auto firstPre : { false, true })
    for (const auto pressBeforeAudio : { false, true })
    {
        BlindSession trial;
        trial.start (firstPre);
        constexpr BlindAnswerPosition old { 0, 0 }, changed { 1, 0 };
        const auto render = [&] (BlindAnswerPosition position) {
            for (int i = 0; i < 3; ++i)
                trial.observeAnswer (trial.command(), true, true, false, 0, position.host, 256, 240, 24000, position);
        };
        for (const auto source : { 2, 1 })
        {
            require (trial.select (source, old), "C16 earns both old anonymous sources");
            render (old);
        }
        require (trial.view (old).played == 3, "C16 second boundary test begins with both credits");
        if (pressBeforeAudio)
        {
            require (trial.select (2, changed), "C16 selects the opposite side before the first new receipt");
            render (changed);
        }
        else
        {
            require (trial.select (1, changed), "C16 tries same anonymous SOURCE after the change");
            render (changed);
            require (trial.view (changed).played == 0 && !trial.reveal (changed),
                     "C16 same-side repress cannot reveal which assignment was chosen");
            require (trial.select (2, changed), "C16 opposite side opens the new receipt window");
            render (changed);
        }
        require (trial.view (changed).played == 2 && !trial.reveal (changed),
                 "C16 credits exactly the new opposite side, even at the callback boundary");
        require (trial.select (1, changed), "C16 returns to the original side");
        render (changed);
        require (trial.view (changed).played == 3 && trial.reveal (changed),
                 "C16 both directions earn credits without exposing the first side");
    }
    for (const auto doChange : { false, true })
    {
        BlindSession trial;
        trial.start (true);
        constexpr BlindAnswerPosition old { 0, 0 }, changed { 1, 0 };
        const auto play = [&] (int source, BlindAnswerPosition position) {
            require (trial.select (source, position), "C16 progressed preference source selects");
            for (int i = 0; i < 3; ++i)
                trial.observeAnswer (trial.command(), true, true, false, 0, position.host, 256, 240, 24000, position);
        };
        play (1, old); play (2, old);
        const auto first = trial.command().epoch();
        require (trial.acceptPreference (1, first, old).has_value(), "C16 first vote actually earned");
        require (trial.nextPreferenceWith (first, [] { return false; }) == BlindSession::NextPreference::started,
                 "C16 starts a new, uncredited round");
        const auto fresh = trial.command().epoch();
        require (trial.view (old).played == 0, "a new round begins without any credited side");
        if (!doChange)
        {
            require (trial.view(old).played == 0 && !trial.revealPreference (fresh, old),
                     "old vote and unchanged timing do not disclose a fresh uncredited round");
            play (1, old);
            require (!trial.revealPreference (fresh, old), "one current side cannot disclose accumulated results");
            play (2, old);
            require (trial.view(old).played == 3 && trial.revealPreference (fresh, old),
                     "both current sides permit a partial result without inventing a new answer");
            continue;
        }
        require (trial.view (changed).needsRelisten && !trial.revealPreference (fresh, changed),
                 "changed timing blocks partial reveal even before either new-round receipt");
        play (1, changed);
        require (trial.view (changed).played == 1 && !trial.revealPreference (fresh, changed),
                 "one freshly heard side still cannot disclose prior votes and the current assignment");
        play (2, changed);
        require (trial.view (changed).played == 3 && trial.revealPreference (fresh, changed),
                 "both newly heard sides restore partial reveal without changing the recorded vote");
    }
    for (const auto firstPre : { false, true })
    {
        const auto actual = [&] (BlindSession& trial, BlindAnswerPosition position, int n = 3, bool bounded = false) {
            for (int i = 0; i < n; ++i)
                trial.observeAnswer (trial.command(), true, true, bounded, position.correction, position.host,
                                     256, 240, 24000, position);
        };
        const auto clockOnly = [] (BlindSession& trial, BlindAnswerPosition position, int n = 1) {
            for (int i = 0; i < n; ++i)
                trial.observeAnswer (trial.command(), false, false, false, position.correction, position.host,
                                     256, 240, 24000, position);
        };
        const auto fillOld = [&] (BlindSession& trial) {
            trial.start (firstPre);
            require (trial.select (1), "row 4/5 prepare first label");
            actual (trial, {});
            require (trial.select (2), "row 4/5 prepare second label");
            actual (trial, {});
        };
        {
            BlindSession trial;
            fillOld (trial);
            constexpr BlindAnswerPosition oneMove { 1, 0 }, settledCorrection { 1, 2 };
            actual (trial, oneMove);
            require (!trial.reveal (oneMove) && !trial.view (oneMove).acceptsGuessAt ({}),
                     "row 5 one settled move holds REVEAL and rejects the old plain GUESS");
            require (trial.select (1, oneMove), "row 5 choose the opposite before the correction settles");
            // A later correction changes the effective read position; no sample at the intermediate
            // address carries over, but the already established anonymous source switch need not repeat.
            actual (trial, settledCorrection);
            require (trial.view (settledCorrection).played == 1 && !trial.reveal (settledCorrection),
                     "row 5 one new actual source after the correction gets one bit");
            require (trial.select (2, settledCorrection), "row 5 now hear the other source");
            actual (trial, settledCorrection);
            require (!trial.view (settledCorrection).acceptsGuessAt ({})
                     && trial.view (settledCorrection).acceptsGuessAt (settledCorrection)
                     && trial.reveal (settledCorrection),
                     "row 5 both new receipts permit only a GUESS made at the new position");
        }
        {
            BlindSession trial;
            trial.start (firstPre);
            require (trial.select (1, {}), "row 4 start with exactly one previously earned source");
            actual (trial, {});
            constexpr BlindAnswerPosition first { 1, 0 }, second { 2, 0 }, third { 3, 0 };
            clockOnly (trial, first, 188); // one-second fixture clock, no attested audio
            require (!trial.reveal (first), "row 4 the first step alone is not evidence of ongoing motion");
            clockOnly (trial, second);
            require (trial.select (1, second), "row 4 choose a source while the host keeps moving");
            actual (trial, second, 96, true); // 24,320 frames beyond transition, not shorter than 0.5 s
            require (!trial.reveal (second), "row 4 one real bounded source still cannot reveal");
            clockOnly (trial, third);
            require (trial.select (2, third), "row 4 switch to the other source at a successive clock");
            actual (trial, third, 96, true);
            require (trial.view (third).played == 3 && trial.view (third).timingNotRelistened,
                     "row 4 ongoing motion keeps two real receipts with the existing uncertainty fact");
            require (trial.reveal (third), "row 4 ongoing motion can reveal after both real sources");
        }
        {
            BlindSession trial;
            fillOld (trial);
            constexpr BlindAnswerPosition first { 1, 0 }, second { 2, 0 }, third { 3, 0 };
            clockOnly (trial, first, 19);
            require (!trial.reveal (first), "one unconfirmed step must not release any previously earned result");
            clockOnly (trial, second, 19); clockOnly (trial, third, 19);
            const auto moving = trial.view (third);
            require (moving.played == 3 && moving.timingNotRelistened && moving.answerPosition.moving,
                     "proved 100ms motion restores only the genuine two already heard sources");
            for (int i = 0; i < 400; ++i)
                trial.observeAnswer (trial.command(), false, false, false, 0, third.host, 256, 240, 24000, third, 0);
            require (trial.view (third).played == 3, "two seconds of stopped callbacks do not make K stationary");
            const auto round = trial.command().epoch();
            require (trial.acceptPreference (1, round, third).has_value()
                     && trial.nextPreferenceWith (round, [] { return true; }) == BlindSession::NextPreference::started,
                     "a motion-scope vote advances to another anonymous draw");
            const auto next = trial.command().epoch();
            require (trial.view (third).played == 0 && trial.view (third).answerPosition.moving,
                     "new round keeps timing but starts without heard bits");
            require (!trial.revealPreference (next, third), "moving timing is not current-round listening credit");
            require (trial.select (1, third), "moving round chooses its first anonymous side");
            actual (trial, third);
            require (trial.view (third).played == 1 && !trial.revealPreference (next, third),
                     "one newly heard side cannot disclose the prior answer");
            require (trial.select (2, third), "moving round chooses its second anonymous side");
            actual (trial, third);
            require (trial.view (third).played == 3 && trial.revealPreference (next, third),
                     "two newly heard sides allow the already earned partial result");
        }
        {
            BlindSession trial;
            fillOld (trial);
            constexpr BlindAnswerPosition first { 1, 0 }, second { 2, 0 };
            clockOnly (trial, first, 188); clockOnly (trial, second);
            require (trial.select (1, second), "row 4 stationarity transition first active label");
            actual (trial, second);
            require (trial.select (2, second), "row 4 stationarity transition second active label");
            actual (trial, second);
            require (trial.view (second).played == 3, "two real labels before settling");
            actual (trial, second, 320);
            require (!trial.reveal (second), "confirmed stable K ends moving authority; re-listen at the settled K");
        }
    }
    NamedSelection selection;
    selection.select (true);
    const auto old = selection.command();
    selection.select (true);
    selection.fail (old, RecoveryReason::ceiling);
    require (selection.command().pre() && selection.command().reason() == RecoveryReason::none,
             "old fault cannot clear or diagnose a newer PRE selection");
    const auto currentSelection = selection.command();
    selection.fail (currentSelection, RecoveryReason::nonFinite);
    selection.end (RecoveryReason::preUnavailable);
    require (! selection.command().pre() && selection.command().reason() == RecoveryReason::nonFinite,
             "first failure and selection closure are one receipt");
    selection.select (true);
    const auto beforeEnd = selection.command();
    selection.end();
    selection.fail (beforeEnd, RecoveryReason::ceiling);
    require (! selection.command().pre() && selection.command().reason() == RecoveryReason::none,
             "explicit END defeats a delayed fault without fabricating a cause");

    using namespace hypha::live_compare_ui;
    Status status;
    status.compensationOff = true;
    require (namedPresentation (status).action == RecoveryAction::none,
             "untouched inactive comparison does not announce an internal PDC condition");
    status.compensationOff = false;
    for (auto reason : { RecoveryReason::restored, RecoveryReason::formatChanged, RecoveryReason::pairChanged })
    {
        status.reason = reason;
        require (namedPresentation (status).action != RecoveryAction::endBlind
            && std::string (namedRecovery (status)).find ("END") == std::string::npos,
            "inactive unity never directs a nonexistent END");
        status.postTarget = 0.5f;
        require (namedPresentation (status).action == RecoveryAction::returnLevel, "held output directs actual RETURN");
        status.postTarget = 1.0f;
    }
    status.contentHeld = true; status.reason = RecoveryReason::none;
    require (namedPresentation (status).action == RecoveryAction::none, "after END a content timing notice has no remedy");
    LiveBlindStatus stopped;
    stopped.reason = RecoveryReason::contentChanged; stopped.contentHeld = true;
    require (blindRecovery (stopped, true).action == RecoveryAction::endBlind, "an invalidated trial needs END, not a content notice");
    stopped.contentHeld = false;
    require (blindRecovery (stopped, true).action == RecoveryAction::endBlind
        && blindRecovery (stopped, true).reason == RecoveryReason::contentChanged,
        "resolved blocker changes the action, never rewrites history");
    status.active = true; status.prolongedWait = true; status.timingUnavailable = true;
    require (namedPresentation (status).action == RecoveryAction::none
        && std::string (namedRecovery (status)) != chainDelayNotice(),
             "unavailable timing, which plays POST, outranks a content notice (INV-LC10)");
    status.contentHeld = false;
    require (namedPresentation (status).action == RecoveryAction::none,
             "unsupported timing never promises automatic admission");
    stopped.prolongedWait = true; stopped.timingUnavailable = true;
    require (blindRecovery (stopped, false).action == RecoveryAction::none,
             "unsupported Blind retains END rather than endless automatic progress");
    BlindSession unavailable;
    require (! unavailable.startWith ([] () -> bool { throw 1; })
        && ! unavailable.command().active(), "CSPRNG failure never publishes a fallback assignment");
    for (bool firstPre : { false, true })
    {
        BlindSession trial;
        trial.start (firstPre);
        const auto first = trial.command();
        require (first.pre() == firstPre && first.stimulus() == 1, "both random mappings work");
        trial.observe (first, false);
        require (! trial.reveal(), "a crossfade alone is not a played source");
        trial.observe (first, true);
        require (! trial.reveal(), "one source is not enough");
        trial.observe (first, false);
        require (trial.view().audible == 0 && trial.view().played == 1,
                 "temporary POST fallback withdraws only the current audible receipt");
        trial.observe (first, true);
        require (trial.view().audible == 1 && trial.view().played == 1,
                 "the next wholly stable block restores the same source receipt");
        require (trial.select (2), "select second");
        const auto second = trial.command();
        require (second.pre() != firstPre, "second is the other source");
        trial.observe (first, true);
        require (trial.view().audible == 0, "late first receipt is not a second receipt");
        require (! trial.reveal(), "late receipt does not unlock reveal");
        trial.observe (second, true);
        require (trial.view().played == 3 && trial.reveal(), "both sources permit reveal without an answer");
        require (trial.view().revealed && trial.view().firstPre == firstPre, "reveal agrees with rendered mapping");
        require (! trial.reveal(), "reveal only once");
        trial.invalidate (second, RecoveryReason::callbackGap);
        trial.invalidate (second, RecoveryReason::unknown);
        require (trial.view().invalidated && ! trial.select (1), "fault after reveal cannot restart");
        require (trial.view().reason == RecoveryReason::callbackGap, "reason and invalidation are inseparable after reveal");
        trial.end();
        require (trial.view().reason == RecoveryReason::callbackGap, "teardown preserves the terminal cause");
        trial.start (! firstPre);
        trial.observe (second, true);
        trial.invalidate (second, RecoveryReason::callbackGap);
        require (trial.view().played == 0 && ! trial.view().invalidated && trial.view().reason == RecoveryReason::none,
                 "old trial cannot affect new trial or its reason");
        const auto current = trial.command();
        trial.end();
        trial.observe (current, true);
        trial.invalidate (current, RecoveryReason::ceiling);
        require (trial.view().reason == RecoveryReason::none, "END seals a clean trial against late failure");
        require (! trial.command().active() && ! trial.reveal(), "END defeats delayed audio receipts");
        trial.start (firstPre);
        require (! trial.select (0) && ! trial.select (3) && ! trial.reveal(), "bad commands are refused");
    }
    // POST の代替は、聞こえる長さ（連続 25 ms 以上）だけ REVEAL で知らせる（折り返しの 1 callback、1024@44.1/48k や
    // 2048@96k の単発は知らせない。2048@48k や連続 25 ms 以上は知らせる）。
    {
        BlindSession brief; brief.start (true);          // SOURCE 1 = PRE が要求されている
        const auto cmd = brief.command();
        brief.observe (cmd, true);
        brief.fallback (cmd, 512, 48000.0);              // 10.7 ms
        require (! brief.view().usedPostFallback, "one short callback of POST during PRE is not disclosed");
        brief.observe (cmd, true);                       // PRE に戻った：次の倒れは別の run
        brief.fallback (cmd, 512, 48000.0);
        brief.observe (cmd, false);                      // 戻りの crossfade は run を切らない
        brief.fallback (cmd, 687, 48000.0);              // 1199 frames = 24.98 ms
        require (! brief.view().usedPostFallback, "separate short runs never add up; just under 25 ms stays undisclosed");
        brief.fallback (cmd, 1, 48000.0);                // 1200 frames = 25 ms
        require (brief.view().usedPostFallback, "25 ms of contiguous POST during PRE is disclosed");
        require (brief.view().fallbackForTiming && ! brief.view().fallbackForCeiling, "the result names timing only when timing did it");
        BlindSession ceiling;
        ceiling.start (true);
        ceiling.fallback (ceiling.command(), 1200, 48000.0, true);
        require (ceiling.view().usedPostFallback && ceiling.view().fallbackForCeiling && ! ceiling.view().fallbackForTiming,
                 "the ceiling is named when the ceiling did it");
        BlindSession mixed;
        mixed.start (true);
        mixed.fallback (mixed.command(), 600, 48000.0, true);
        mixed.fallback (mixed.command(), 600, 48000.0);
        require (mixed.view().fallbackForCeiling && mixed.view().fallbackForTiming, "a run of both names both");
        for (const auto [frames, rate] : { std::pair { 1024, 48000.0 }, std::pair { 1024, 44100.0 }, std::pair { 2048, 96000.0 } })
        {
            BlindSession single; single.start (true);
            single.fallback (single.command(), frames, rate);
            require (! single.view().usedPostFallback, "a single callback shorter than 25 ms is not disclosed");
            single.observe (single.command(), true);
            single.fallback (single.command(), frames, rate);
            require (! single.view().usedPostFallback, "two runs separated by audible PRE are not added together");
        }
        BlindSession one; one.start (true);
        one.fallback (one.command(), 2048, 48000.0);     // 42.7 ms の 1 callback
        require (one.view().usedPostFallback, "a single long callback is disclosed");
        BlindSession postSide; postSide.start (false);   // SOURCE 1 = POST
        postSide.fallback (postSide.command(), 96000, 48000.0);
        require (! postSide.view().usedPostFallback, "POST while POST is requested is not a fallback");
        BlindSession across; across.start (true);
        across.fallback (across.command(), 512, 48000.0);
        across.reset(); across.start (true);
        across.fallback (across.command(), 512, 48000.0);
        require (! across.view().usedPostFallback, "a new trial starts its own run");
    }
    // REVEAL fixes what RESULT tells: a stop, a seek or another choice afterwards adds nothing (INV-LC19).
    const auto hear = [&] (BlindSession& trial)
    {
        for (int source : { 1, 2 })
        {
            require (trial.select (source), "select a source to hear");
            trial.observe (trial.command(), true);
        }
    };
    for (bool firstPre : { false, true })
    {
        const int preSource = firstPre ? 1 : 2;
        const auto standIn = [&] (BlindSession& trial, bool ceiling = false)
        {
            require (trial.select (preSource), "the source that is PRE");
            for (int block = 0; block < 60; ++block) trial.fallback (trial.command(), 512, 48000.0, ceiling); // a stopped DAW
        };
        BlindSession clean; clean.start (firstPre); hear (clean);
        require (clean.reveal() && ! clean.view().usedPostFallback, "nothing stood in while listening");
        standIn (clean); standIn (clean, true);
        require (clean.view().revealed && ! clean.view().usedPostFallback && ! clean.view().fallbackForTiming
                 && ! clean.view().fallbackForCeiling, "POST after REVEAL never joins RESULT");
        clean.invalidate (clean.command(), RecoveryReason::pairChanged);
        require (clean.view().invalidated && clean.view().reason == RecoveryReason::pairChanged && ! clean.view().usedPostFallback,
                 "the fixed facts leave the terminal reason intact");
        // Negative control: what really stood in before REVEAL stays told, with its own cause only.
        BlindSession real; real.start (firstPre); hear (real); standIn (real); hear (real);
        require (real.view().usedPostFallback && real.reveal() && real.view().usedPostFallback
                 && real.view().fallbackForTiming && ! real.view().fallbackForCeiling, "a real substitute stays in RESULT");
        standIn (real, true);
        require (real.view().fallbackForTiming && ! real.view().fallbackForCeiling, "a later ceiling never rewrites its cause");
        // A short run left open at REVEAL does not become a disclosure afterwards.
        BlindSession open; open.start (firstPre); hear (open);
        require (open.select (preSource), "PRE for the open run");
        open.fallback (open.command(), 1000, 48000.0);
        require (open.reveal(), "REVEAL in an open run");
        open.fallback (open.command(), 1000, 48000.0);
        require (! open.view().usedPostFallback, "a run that passes 25 ms after REVEAL is not told");
        // A preference round: up to its answer it counts, after the answer and after REVEAL it does not.
        BlindSession answered; answered.start (firstPre); hear (answered);
        const auto epoch = answered.command().epoch();
        require (answered.acceptPreference (1, epoch).has_value(), "the round is answered");
        standIn (answered);
        require (! answered.view().usedPostFallback && answered.revealPreference (epoch)
                 && ! answered.view().usedPostFallback, "a stop between the last answer and REVEAL is not told");
        standIn (answered);
        require (! answered.view().usedPostFallback, "nor is one after REVEAL");
        BlindSession during; during.start (firstPre); hear (during); standIn (during); hear (during);
        const auto round = during.command().epoch();
        require (during.acceptPreference (1, round).has_value() && during.view().usedPostFallback
                 && during.revealPreference (round) && during.view().usedPostFallback, "POST during the answered round stays told");
        BlindSession next; next.start (firstPre); hear (next);
        const auto before = next.command().epoch();
        require (next.acceptPreference (1, before).has_value()
                 && next.nextPreferenceWith (before, [firstPre] { return firstPre; }) == BlindSession::NextPreference::started,
                 "the next round starts");
        standIn (next);
        require (next.view().usedPostFallback && next.view().epoch == before + 1, "an answered round never hides the next one's facts");
        next.start (firstPre); hear (next);
        require (! next.view().usedPostFallback && next.reveal() && ! next.view().usedPostFallback, "a new trial starts clean");
    }
    std::cout << "Live Blind session: PASS (both mappings, late receipts, faults, END, restart, brief fallback, RESULT fixed at REVEAL)\n";
}
