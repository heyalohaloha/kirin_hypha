#pragma once

// A press on a MATCH choice that is refused as stale must never look like nothing happened. Included
// at the end of LiveCompareNoticeProductChecks.h: its rig and private access are used here.
namespace hypha::tests::editor_product
{
struct StaleChoicePopup
{
    using Type = live_compare_ui::MatchChoicePopup KirinHyphaEditor::*;
    friend Type privateMember (StaleChoicePopup);
};
template struct PrivateAccess<StaleChoicePopup, &KirinHyphaEditor::matchChoicePopup>;
struct StaleBlindOpen
{
    using Type = bool KirinHyphaEditor::*;
    friend Type privateMember (StaleBlindOpen);
};
template struct PrivateAccess<StaleBlindOpen, &KirinHyphaEditor::liveBlindOpen>;
struct StaleRetry
{
    using Type = std::function<void()> KirinHyphaEditor::*;
    friend Type privateMember (StaleRetry);
};
template struct PrivateAccess<StaleRetry, &KirinHyphaEditor::liveMatchRetry>;
struct StaleOpenBlind
{
    using Type = void (KirinHyphaEditor::*) (std::optional<std::uint64_t>);
    friend Type privateMember (StaleOpenBlind);
};
template struct PrivateAccess<StaleOpenBlind, &KirinHyphaEditor::openLiveBlind>;

inline int refusedLocksLeft = 0, lockAsks = 0;

inline void verifyRefusedMatchPress()
{
    using namespace live_compare;
    NoticeRig rig;
    rig.expectOrdinaryAudio = false;
    rig.chainGain = 0.5f; // POST is 6 dB under PRE: a real measurement gives about -6 dB
    rig.selectPair(); rig.advance (0.2);
    require (rig.post->startLiveCompare() == StartResult::started, "LISTEN starts for the refused press");
    rig.advance (5.0); // enough history to measure again
    auto& live = rig.post.get()->*privateMember (NoticeLiveState {});
    auto& popup = rig.editor.get()->*privateMember (StaleChoicePopup {});
    const auto press = [&] (const MatchPlan& plan)
    { (rig.editor.get()->*privateMember (NoticeMatchChoice {})) (plan, 2); };
    const auto gain = [&] { return live.gain.load(); };
    MatchPlan approved; // "raise PRE by +3 dB only", as the user saw it
    approved.needsApproval = true; approved.neededPreGainDb = 7.0; approved.lowerPostGainDb = -7.0;
    approved.preGainDb = approved.limitedPreGainDb = 3.0; approved.prePeakDbtp = -30.0; approved.ceilingDbtp = -1.0;

    // Only the format try-lock is lost: the same press takes on a later tick, with the approved value.
    loseLiveMatchFormatLockForTest = [] { ++lockAsks; return refusedLocksLeft-- > 0; };
    refusedLocksLeft = 2; lockAsks = 0;
    press (approved);
    require (gain() == 1.0f, "a refused press changes no gain at once");
    rig.advance (0.3);
    require (lockAsks == 3 && std::abs (gain() - std::pow (10.0f, 3.0f / 20.0f)) < 1.0e-4f
                 && rig.post->liveCompareStatus().matchLimited && ! popup.isVisible(),
             "a lost format try-lock is retried inside the same press");

    // Lost four times: told, and the same choice stays; nothing is measured again.
    const auto kept = gain();
    MatchPlan again = approved; again.preGainDb = again.limitedPreGainDb = 2.0;
    refusedLocksLeft = 100; lockAsks = 0;
    press (again);
    rig.advance (0.5);
    require (lockAsks == 4 && gain() == kept && popup.isVisible() && popup.noteText().isEmpty()
                 && ! live.namedMatchPending, "after three retries the same choice is offered again");
    loseLiveMatchFormatLockForTest = nullptr;
    popup.close();

    // Something changed: say so, show the new value, and wait for another press.
    for (const int changed : { 0, 1, 2, 3 }) // generation, history proof, compensation, gain lease
    {
        rig.advance (4.0);
        const auto before = gain();
        const bool wasMatched = rig.post->liveCompareStatus().matched;
        MatchPlan stale = approved;
        if (changed == 0) { stale.generationBound = true; stale.generation = rig.post->liveCompareStatus().sessionGeneration + 1; }
        if (changed == 1) { stale.proofBound = true; stale.proof = ~std::uint64_t {}; }
        if (changed == 2) { stale.compensationProofBound = true; stale.compensationProof = live.compensationState.load() + 2; }
        if (changed == 3) live.gainRevision.fetch_add (1);
        press (stale);
        if (changed == 3) live.gainRevision.fetch_add (1);
        for (int n = 0; n < 120 && ! popup.isVisible(); ++n) rig.advance (0.1);
        require (popup.isVisible() && popup.noteText() == "The sound changed, so it was measured again.",
                 "a changed condition shows the choice again and says why");
        require (i18n::translate (popup.noteText(), i18n::Language::japanese)
                     == juce::String::fromUTF8 (u8"音が変わったので再測定しました。"), "the reason has Japanese");
        if (changed == 0) writeReview (*rig.editor, "match-measured-again"); // only with KIRIN_HYPHA_COMPACT_REVIEW_DIR
        rig.advance (1.0);
        require (popup.isVisible() && gain() == before && rig.post->liveCompareStatus().matched == wasMatched,
                 "the new value is not applied until it is pressed");
        require (! popup.option (2).isVisible(), "a plan that needs no approval has one button");
        popup.option (1).onClick();
        rig.advance (0.3);
        require (! popup.isVisible() && std::abs (gain() - 0.5f) < 0.05f && rig.post->liveCompareStatus().matched,
                 "pressing applies the new value");
    }

    loseLiveMatchFormatLockForTest = [] { ++lockAsks; return refusedLocksLeft-- > 0; };
    // BLIND が開いたら、次の回のやり直しは捨てる（BLIND の中で MATCH を変えない）。
    auto& waiting = rig.editor.get()->*privateMember (StaleRetry {});
    popup.close();
    refusedLocksLeft = 1; lockAsks = 0;
    press (again);
    require (static_cast<bool> (waiting), "the refused press waits for the next tick");
    (rig.editor.get()->*privateMember (StaleOpenBlind {})) (std::nullopt);
    require (rig.editor.get()->*privateMember (StaleBlindOpen {}), "BLIND opens over the waiting retry");
    rig.advance (0.5);
    require (lockAsks == 1 && ! waiting && ! popup.isVisible() && ! live.namedMatchPending,
             "a retry waiting when BLIND opens is dropped");
    loseLiveMatchFormatLockForTest = nullptr;
}
}
