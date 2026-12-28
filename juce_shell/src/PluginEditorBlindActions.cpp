#include "PluginEditor.h"

#if ! KIRIN_HYPHA_PRE_DISPLAY
bool KirinHyphaEditor::blindRunning() const
{
    return localBlindOpen || liveBlindOpen || processorRef.referenceStartView().kind == hypha::reference_audition::ReferenceStartIntent::Kind::versionBlind
        || processorRef.referenceAuditionSnapshot().blindPhase
        != hypha::reference_audition::BlindPhase::inactive;
}

hypha::blind_ui::ScreenComponent* KirinHyphaEditor::activeBlindScreen()
{
    if (localBlindOpen) return nullptr;
    if (liveBlindOpen) return &liveBlindView;
    return blindRunning() ? &versionBlindView : nullptr;
}

void KirinHyphaEditor::requestBlindStart()
{
    if (blindRunning()) return;
    if (observatoryDomain == hypha::observatory::Domain::reference)
    {
        showActionRefusal (referenceView.requestVersionBlind());
        return;
    }
    // The host can prepare after the last editor tick. Check the processor again on this press.
    if (processorRef.isRecording())
        showActionRefusal ("Finish Record before PRE / POST Blind");
    else if (! isPost || ! processorRef.localBlindProductSupported())
        showActionRefusal (processorRef.stereoWorkflowsSupported() ? "Try BLIND again when POST is ready"
                                                                  : "Use mono or stereo. Retry when ready.");
    else if (const auto* reason = liveCompareEntryRefusal (true); *reason != 0)
        showActionRefusal (reason);
    else
        openLiveBlind();
}

void KirinHyphaEditor::requestBlindSource (int source)
{
    if (localBlindOpen)
    {
        if (! localBlindView.requestSource (source)) localBlindView.setActionNotice ("SWITCH FAILED. CHOOSE AGAIN");
    }
    else if (auto* screen = activeBlindScreen())
    {
        if (! screen->requestSource (source))
            screen->setActionNotice (screen->sourceReason().isNotEmpty() ? screen->sourceReason()
                                                                         : juce::String ("SWITCH FAILED. CHOOSE AGAIN"));
    }
}

void KirinHyphaEditor::requestBlindReveal()
{
    if (localBlindOpen)
    {
        if (! localBlindView.requestReveal()) localBlindView.setActionNotice ("CHOOSE AN ANSWER AFTER BOTH PASSES");
    }
    else if (auto* screen = activeBlindScreen())
    {
        if (! screen->requestReveal()) screen->setActionNotice (screen->screen().guessOpen && screen->screen().guessAnswer == 0
            ? "Choose an answer first" : "Hear both sources first");
    }
}

void KirinHyphaEditor::requestBlindEnd()
{
    if (localBlindOpen) localBlindView.requestEnd();
    else if (auto* screen = activeBlindScreen()) screen->requestEnd();
}
#endif
