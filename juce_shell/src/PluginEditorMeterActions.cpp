#include "PluginEditor.h"
#include "HyphaDialog.h"

void KirinHyphaEditor::requestMeterSessionReset()
{
    if (refusedByBlind()) return;
    if (meterResetDialog != nullptr) return;
    meterResetDialog = hypha::dialog::meterReset (*this);
    const juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    const juce::Component::SafePointer<juce::AlertWindow> dialog (meterResetDialog.get());
    hypha::dialog::ask (*meterResetDialog, *this, juce::ModalCallbackFunction::create ([safe, dialog] (int result)
    {
        if (safe == nullptr || dialog == nullptr || safe->meterResetDialog.get() != dialog.getComponent()) return;
        safe->meterResetDialog.reset();
        if (result != 1 || ! safe->isShowing()) return;
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        if (safe->localBlindOpen || safe->liveBlindOpen || safe->processorRef.referenceAuditionSnapshot().blindPhase
            != hypha::reference_audition::BlindPhase::inactive) return;
       #endif
        safe->performMeterSessionReset();
    }));
    if (auto* cancel = meterResetDialog->getButton (0)) cancel->grabKeyboardFocus();
}

void KirinHyphaEditor::performMeterSessionReset()
{
    observatoryView.invalidateSessionPresentation();
    soundPresentationGate.clear();
    soundPresentationBusy = false;
    soundLastPresentedSource = {};
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    clearAnalysisOwnerLabel();
   #endif
    if (! processorRef.resetMeterSession())
    {
        showRefusal ("Reset failed. Retry Reset Meter Session");
        return;
    }
    for (auto id : { hypha::fault::Id::reset, hypha::fault::Id::clear }) feedbackStrip.faults.resolved (id);
    observatoryView.setMeasureFilePresentation (0);
    observatoryView.forgetResultRecords();
    observatoryView.setMeasureSound ({}, {}, {});
    observatoryWatchDisplay = {};
    haveObservatoryWatchDisplay = false;
    observatoryView.setWatchDisplay ({}, false);
}

void KirinHyphaEditor::requestPeakClipClear()
{
    if (refusedByBlind()) return;
    if (! processorRef.clearMeterPeakClipHolds()) showRefusal ("TP / Clip not cleared. Retry CLEAR");
    else feedbackStrip.faults.resolved (hypha::fault::Id::clear);
}
