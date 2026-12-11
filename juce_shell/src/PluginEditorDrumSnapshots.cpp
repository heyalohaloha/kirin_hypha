#include "PluginEditor.h"
#include "HyphaSnapshotSource.h"
#include "HyphaAnalysisUiText.h"
#if ! KIRIN_HYPHA_PRE_DISPLAY
void KirinHyphaEditor::refreshDrumSnapshots (bool liveInput)
{
    hypha::snapshots::Source source (processorRef);
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto requestedTarget = KIRIN_TARGET_DELTA;
    if (!drumNavigation) drumNavigation = std::make_unique<KirinAttackNavigationV2>();
    auto* navigation = drumNavigation.get();
    auto target = attackView.snapshotTargetV2();
    const auto navStatus = source.navigation (requestedTarget, *navigation);
    if (navStatus == KIRIN_SNAPSHOT_SUCCESS)
    {
        const auto count = std::min (navigation->count, KIRIN_ATTACK_NAVIGATION_CAPACITY);
        drumNavigationKeys.assign (navigation->events, navigation->events + count);
        if (! attackView.setNavigationV2 (navigation->header, drumNavigationKeys, navigation->post,
                                          navigation->pre, now, liveInput && ! processorRef.isNonRealtime()))
        {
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
            juce::String owners;
            processorRef.pollAnalysisSlotLabel (owners);
            attackView.setAnalysisUnavailable (hypha::analysis_ui::slotsInUseStatus (owners));
            observatoryView.setAttackPaired (false);
            return;
        }
    }
    if (navStatus == KIRIN_SNAPSHOT_RETIRED || navStatus == KIRIN_SNAPSHOT_UNSUPPORTED)
    {
        attackView.retireV2 (navStatus == KIRIN_SNAPSHOT_RETIRED);
        observatoryView.setAttackPaired (false);
        nextDrumSummaryMs = 0.0;
        return; // Navigation must be established again before admitting aggregate facts.
    }
    if (navStatus == KIRIN_SNAPSHOT_SUCCESS && attackView.presentationSnapshotV2().live && now >= nextDrumSummaryMs)
    {
        nextDrumSummaryMs = now + 250.0;
        if (!drumSummary) drumSummary = std::make_unique<KirinAttackBandSummaryV2>();
        auto* summary = drumSummary.get();
        if (source.summary (target, attackView.band(), *summary) == KIRIN_SNAPSHOT_SUCCESS)
            attackView.setSummarySnapshotV2 (*summary, juce::Time::getMillisecondCounterHiRes());
    }
    const auto token = attackView.singleRequestToken();
    if (token != 0)
    {
        KirinAttackSingleSnapshotV2 single {};
        if (source.single (token, single) == KIRIN_SNAPSHOT_SUCCESS)
            attackView.setSingleSnapshotV2 (single, juce::Time::getMillisecondCounterHiRes());
    }
    attackView.presentationTick (liveInput);
}
#endif
