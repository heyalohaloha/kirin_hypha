#include "PluginEditor.h"
#include "HyphaSnapshotSource.h"
#include "HyphaAnalysisUiText.h"
#if ! KIRIN_HYPHA_PRE_DISPLAY
void KirinHyphaEditor::refreshDrumSnapshots (bool liveInput)
{
    hypha::snapshots::Source source (processorRef);
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto requestedTarget = KIRIN_TARGET_DELTA;
    if (!liveInput) clearAnalysisOwnerLabel();
    if (!drumNavigation) drumNavigation = std::make_unique<KirinAttackNavigationV2>();
    auto* navigation = drumNavigation.get();
    auto target = attackView.snapshotTargetV2();
    using namespace hypha::analysis_presentation;
    const auto navSource = processorRef.analysisPresentationSource();
    const auto nav = source.navigationPresentation (requestedTarget, *navigation);
    const auto navStatus = nav.wire;
    const auto recordRead = [&] (size_t i, Source before, Status status)
    {
        auto& gate = attackReadGates[i];
        const auto after = processorRef.analysisPresentationSource();
        if (!before.same (after)) { gate.clear(); attackReadBusy[i] = true; return Decision::empty; }
        attackReadBusy[i] = status != Status::ready;
        return gate.observe (before, status, liveInput, now, 1);
    };
    const auto navDecision = recordRead (0, navSource, nav.status);
    analysisLineReadBusy = attackReadBusy[0];
    if (nav.status == Status::busy || (nav.status == Status::ready && navDecision == Decision::empty))
    {
        KirinAttackPairEventBatch availability {};
        if (nav.status == Status::busy && processorRef.pollAttackPairEvents (availability)
            && availability.status == KIRIN_SPECTRUM_IN_USE)
        {
            const auto owners = refreshAnalysisOwnerLabel (liveInput);
            attackView.setPresentationBusyHidden (false);
            attackView.setAnalysisUnavailable (hypha::analysis_ui::slotsInUseStatus (owners));
            observatoryView.setAttackPaired (false);
            analysisLineReadBusy = true;
            return;
        }
        bool hide = navDecision != Decision::held;
        for (size_t i = 1; i < attackReadGates.size(); ++i)
            if (attackReadBusy[i] && attackReadGates[i].observe (navSource, Status::busy, liveInput, now, 1) != Decision::held)
                hide = true;
        attackView.setPresentationBusyHidden (hide);
        analysisLineReadBusy = true;
        if (!liveInput) attackView.presentationTick (false);
        return; // no new packet, no new capture and no new measurement request from this tick
    }
    attackView.setPresentationBusyHidden (false);
    if (navStatus == KIRIN_SNAPSHOT_SUCCESS)
    {
        analysisOwnerReadBusy = false;
        analysisLastPresentedSource = navSource;
        const auto count = std::min (navigation->count, KIRIN_ATTACK_NAVIGATION_CAPACITY);
        drumNavigationKeys.assign (navigation->events, navigation->events + count);
        if (! attackView.setNavigationV2 (navigation->header, drumNavigationKeys, navigation->post,
                                          navigation->pre, now, liveInput && ! processorRef.isNonRealtime()))
        {
            attackReadGates[0].clear();
            analysisLineReadBusy = true;
            attackView.setPresentationBusyHidden (true);
            attackView.presentationTick (liveInput);
            return; // A rejected header cannot select a new PRE/POST target or admit its summary.
        }
        observatoryView.setAttackPaired ((navigation->header.flags & 1u) != 0);
        target = navigation->header.target;
    }
    else
    {
        KirinAttackPairEventBatch availability {};
        if (processorRef.pollAttackPairEvents (availability) && availability.status == KIRIN_SPECTRUM_IN_USE)
        {
            const auto owners = refreshAnalysisOwnerLabel (liveInput);
            attackView.setAnalysisUnavailable (hypha::analysis_ui::slotsInUseStatus (owners));
            observatoryView.setAttackPaired (false);
            return;
        }
    }
    if (navStatus == KIRIN_SNAPSHOT_RETIRED || navStatus == KIRIN_SNAPSHOT_UNSUPPORTED)
    {
        for (auto& gate : attackReadGates) gate.clear();
        attackReadBusy = {};
        attackView.retireV2 (false);
        observatoryView.setAttackPaired (false);
        nextDrumSummaryMs = 0.0;
        return; // Navigation must be established again before admitting aggregate facts.
    }
    if (nav.status == Status::wrongShape)
    {
        attackView.setPresentationBusyHidden (true);
        analysisLineReadBusy = true;
        return;
    }
    if (navStatus == KIRIN_SNAPSHOT_SUCCESS && attackView.presentationSnapshotV2().live && now >= nextDrumSummaryMs)
    {
        nextDrumSummaryMs = now + 250.0;
        if (!drumSummary) drumSummary = std::make_unique<KirinAttackBandSummaryV2>();
        auto* summary = drumSummary.get();
        const auto stamp = processorRef.analysisPresentationSource();
        const auto result = source.summaryPresentation (target, attackView.band(), *summary);
        const auto decision = recordRead (1, stamp, result.status);
        if (decision == Decision::current)
            attackView.setSummarySnapshotV2 (*summary, juce::Time::getMillisecondCounterHiRes());
    }
    const auto token = attackView.singleRequestToken();
    if (token != 0)
    {
        KirinAttackSingleSnapshotV2 single {};
        const auto stamp = processorRef.analysisPresentationSource();
        const auto result = source.singlePresentation (token, single);
        const auto decision = recordRead (2, stamp, result.status);
        if (decision == Decision::current)
            attackView.setSingleSnapshotV2 (single, juce::Time::getMillisecondCounterHiRes());
    }
    if (!attackView.presentationSnapshotV2().live) { attackReadGates[1].clear(); attackReadBusy[1] = false; }
    if (token == 0) { attackReadGates[2].clear(); attackReadBusy[2] = false; }
    bool hide = false;
    for (size_t i = 1; i < attackReadGates.size(); ++i)
        if (attackReadBusy[i])
        {
            analysisLineReadBusy = true;
            if (attackReadGates[i].observe (navSource, Status::busy, liveInput, now, 1) != Decision::held) hide = true;
        }
    attackView.setPresentationBusyHidden (hide);
    attackView.presentationTick (liveInput);
}
#endif
