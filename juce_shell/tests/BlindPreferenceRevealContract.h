#pragma once
#include "../src/HyphaLiveBlindComponent.h"
#include "../src/HyphaBlindResultImage.h"
#include "../src/HyphaLanguage.h"

namespace hypha::tests::blind_preference_component_test
{
struct RevealSurface { bool revealShown, guidanceShown; };
static_assert (blind_ui::showBlindActionNotice (true, true, true, true, false));
static_assert (! blind_ui::showBlindActionNotice (true, true, true, false, false));
static_assert (! blind_ui::showBlindActionNotice (true, true, false, true, true));
static_assert (! blind_ui::showBlindActionNotice (true, false, true, true, false));
static_assert (blind_ui::showBlindActionNotice (true, false, false, false, false));
static_assert (blind_ui::showRevealRetry (true, false, RevealSurface { true, false }));
static_assert (! blind_ui::showRevealRetry (false, false, RevealSurface { true, false }));
static_assert (! blind_ui::showRevealRetry (true, false, RevealSurface { true, true }));
static_assert (! blind_ui::showRevealRetry (true, true, RevealSurface { true, false }));

struct Harness
{
    live_blind_ui::Component view;
    live_compare::LiveBlindStatus status;
    unsigned accepted = 0, nextCalls = 0, revealRequests = 0;
    bool randomFails = false, rejectsAnswer = false, rejectsReveal = false, nextPending = false, fixtureFirstA = true;
    explicit Harness (int rounds, bool candidate, const juce::File& preferenceFile)
    {
        view.setPreferenceFile(preferenceFile); view.setPreferenceRounds(rounds);
        status.stage = live_compare::BlindStage::active; status.generation = 17;
        status.trial.epoch = 6; status.trial.selected = 2; status.trial.active = true;
        status.candidate = candidate;
        view.onPreferenceAnswer = [this] (int source, std::uint64_t generation, std::uint32_t epoch) -> std::optional<bool> {
            if (rejectsAnswer || generation != status.generation || epoch != status.trial.epoch
                || !status.trial.hasCurrentRevealCredit() || (source != 1 && source != 2)) return {};
            ++accepted;
            return (source == 1) == fixtureFirstA;
        };
        view.onPreferenceNext = [this] (std::uint64_t generation, std::uint32_t epoch) {
            ++nextCalls;
            if (nextPending || generation != status.generation || epoch != status.trial.epoch) return false;
            if (randomFails) { status.stage = live_compare::BlindStage::failed; publish(); return false; }
            ++status.trial.epoch; status.trial.played = 0;
            // The hidden fixture sequence deliberately repeats, rather than alternates.
            fixtureFirstA = (accepted + 1) % 3 != 0;
            publish(); // Exercise reentrant status refresh inside the callback.
            return true;
        };
        view.onReveal = [this] {
            ++revealRequests;
            // Model the response, not a forced RESULT. The actual processor still owns
            // permission, source receipt, epoch and settled-position validation.
            if (rejectsReveal || status.stage != live_compare::BlindStage::active
                || status.generation != view.state().generation || status.trial.epoch != view.state().trial.epoch
                || !status.trial.hasCurrentRevealCredit() || (view.preferenceTrial().planned() > 0 && accepted == 0)) return;
            status.trial.revealed = true; status.trial.firstPre = fixtureFirstA; publish();
        };
        publish();
    }
    void publish()
    {
        if (status.stage == live_compare::BlindStage::active && status.generation != view.state().generation)
            fixtureFirstA = true;
        if (! status.trial.revealed) status.trial.firstPre = false;
        view.setState(status,true,1.0f);
    }
    void heard (int mask) { status.trial.played = mask; publish(); }
    void choose (int source) { view.onGuess(source); }
    bool reveal() { return view.requestReveal() && status.trial.revealed; }
};

template <typename Require>
void verifyRevealGate (Require require, const juce::File& file)
{
    for (int rounds : {5,10}) for (bool candidate : {false,true}) {
        Harness h(rounds,candidate,file);
        for (int i=0; i<rounds; ++i) {
            require(h.view.preferenceTrial().roundNumber()==unsigned(i+1),"component round number advances");
            require(!h.view.screen().guessOpen,"round begins unheard"); h.choose(1);
            require(h.accepted==unsigned(i),"unheard choice never reaches authority");
            h.heard(1); require(!h.view.screen().guessOpen,"one side cannot answer");
            h.heard(3); require(h.view.screen().guessOpen,"both actual sides allow answer");
            if (i == 0)
            {
                require(!h.reveal() && h.revealRequests==0
                    && h.view.screen().instruction!="Reveal the sources when ready"
                    && h.view.screen().unguidedInstruction!="Reveal the sources when ready",
                    "no answer: neither direct REVEAL nor an unavailable invitation is exposed");
            }
            h.rejectsAnswer=true; h.choose(1); h.rejectsAnswer=false;
            require(h.view.trialSummary().total()==unsigned(i),"authority rejection records no vote");
            h.choose(1);
            require(h.view.trialSummary().total()==unsigned(i+1),"one accepted vote per round");
            require(h.status.trial.selected==2,"round preserves anonymous selected source");
            if (i+1<rounds)
            {
                require(h.view.preferenceTrial().playedMask()==0 && h.status.trial.played==0,
                    "reentrant next clears the old round's played receipts");
                require(h.view.preferenceTrial().canReveal() && !h.view.screen().revealEnabled
                    && !h.reveal() && h.revealRequests==0,
                    "a historical answer does not authorise REVEAL for an unheard new assignment");
            }
            else require(h.view.screen().revealEnabled && h.status.trial.hasCurrentRevealCredit(),
                    "the final accepted answer with the current receipt makes REVEAL available");
        }
        require(h.nextCalls==unsigned(rounds-1) && !h.status.trial.revealed,"last answer does not auto reveal or rerandomise");
        h.choose(2); require(h.accepted==unsigned(rounds),"completion refuses extra vote");
        h.rejectsReveal=true;
        require(!h.reveal() && h.revealRequests==1 && !h.status.trial.revealed,
            "a stale UI request does not override processor rejection");
        h.rejectsReveal=false;
        require(h.reveal() && h.revealRequests==2, "the final current-epoch request opens RESULT");
        require(!h.view.screen().guessShown && h.view.screen().preferenceResultText.isNotEmpty(),"result uses independent pane not old answer row");
        require(h.view.resultFacts().showAssignment, "fully answered result shows final assignment");
        require(h.view.resultFacts().preference.total()==unsigned(rounds),"SAVE IMAGE gets exact answered count");
        h.status.stage=live_compare::BlindStage::idle; h.publish();
        require(h.view.trialSummary().total()==0,"END clears memory and details");
    }
    for (int rounds : {5,10}) for (bool candidate : {false,true})
    {
        Harness pending(rounds,candidate,file); pending.nextPending=true;
        const auto answeredEpoch=pending.status.trial.epoch;
        pending.heard(3); pending.choose(1);
        require(pending.status.trial.epoch==answeredEpoch && pending.accepted==1
            && pending.view.screen().revealEnabled && pending.reveal() && pending.revealRequests==1
            && pending.view.resultFacts().showAssignment,
            "early REVEAL can use the still-current answered assignment while next is pending");
        Harness h(rounds,candidate,file); h.heard(3); h.choose(2); h.heard(1);
        require(!h.reveal() && h.revealRequests==0, "one current side cannot reveal a previous answer");
        h.heard(3);
        h.status.trial.needsRelisten=true; h.publish();
        require(!h.reveal() && h.revealRequests==0, "a retained mask cannot bypass relistening");
        h.status.trial.needsRelisten=false; h.status.trial.creditCoherent=false; h.publish();
        require(!h.reveal() && h.revealRequests==0, "a retained mask cannot bypass an incoherent receipt");
        h.status.trial.creditCoherent=true; h.publish();
        require(h.view.screen().revealEnabled && h.reveal() && h.revealRequests==1,
            "early REVEAL works after both current sides without requiring a second vote");
        require(h.view.trialSummary().total()==1 && !h.view.trialSummary().chance.available,"partial reveal counts no unanswered round or probability");
        require(!h.view.resultFacts().showAssignment && !h.view.resultFacts().firstPre &&
                h.view.screen().sourceOne=="SOURCE 1" && h.view.screen().sourceTwo=="SOURCE 2",
                "early disclosure reports historical answers but no unpublished epoch mapping, even to export");
        require(h.view.screen().preferenceResultNote.contains(i18n::tr("Only answered rounds count. The unanswered sources stay anonymous.")),
                "early result explains why this anonymous round has no mapping");
        require(!h.view.screen().preferenceResultText.containsChar('\n'),"one answer has only result line");
    }
}
}
