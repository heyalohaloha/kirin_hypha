#include "PluginProcessor.h"

// The current A (POST output) level for Reference tracking: one Observatory frame, no meter history.
hypha::reference_audition::LiveALevel KirinHyphaProcessorBase::referenceCurrentALevel() const
{
    KirinObservatoryFrame frame {};
    const bool received = pollObservatoryFrame (frame);
    return hypha::reference_audition::liveALevel (frame, received, heartbeatLive(), isPlaying());
}

// 2026-10-03（R-12）：B・C・V の MATCH が上限（True Peak）を超えるとき、利用者が承認すれば
// A（POST の出力全体）を差だけ下げて合わせる。参照は元の音量のまま。承認した量は試聴の後も、利用者が RETURN で
// 戻すまで保つ。live 比較・Blind が POST を取っている・下げているあいだは下げない（POST を二重に下げない。出力の
// 持ち主の表 OutputOwnership.h）。

hypha::reference_audition::LowerAApproval KirinHyphaProcessorBase::approveReferenceLowerA (
    const hypha::reference_audition::LowerAOffer& offer)
{
    using Approval = hypha::reference_audition::LowerAApproval;
    refreshLicenseForUserAction();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (! licenseIsOs() || referenceAuditionController == nullptr || role != Role::Post) return Approval::refused;
    if (outputDecision (hypha::output_owner::Activity::lowerA).refused()) return Approval::postInUse;
    const auto result = referenceAuditionController->approveLowerAAndPlay (offer);
    if (result == Approval::lowered) requestServiceTimer();  // 下げ終わってから鳴らす待ちを回す
    return result;
   #else
    juce::ignoreUnused (offer);
    return Approval::refused;
   #endif
}

void KirinHyphaProcessorBase::returnReferenceLevelToNormal()
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (referenceAuditionController != nullptr) referenceAuditionController->returnAToNormalLevel();
   #endif
}

double KirinHyphaProcessorBase::referenceHeldAttenuationDb() const noexcept
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    return referenceAuditionController != nullptr ? referenceAuditionController->heldAttenuationDb() : 0.0;
   #else
    return 0.0;
   #endif
}

void KirinHyphaProcessorBase::cancelReferenceMediaReattach (const void* editor) noexcept
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (referenceAuditionController) referenceAuditionController->cancelVersionMediaReattach (editor);
   #else
    juce::ignoreUnused (editor);
   #endif
}

// A press that had to wait for the end of an A/B: its number and song, taken then and answered later.
hypha::reference_audition::WaitedPress KirinHyphaProcessorBase::referencePressNow (int slot) const
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (referenceAuditionController != nullptr) return referenceAuditionController->pressNow (slot);
   #endif
    juce::ignoreUnused (slot);
    return {};
}

void KirinHyphaProcessorBase::answerWaitedReferencePress (std::optional<hypha::reference_audition::WaitedPress> press)
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (referenceAuditionController != nullptr) referenceAuditionController->answerWaitedPress (std::move (press));
   #endif
    juce::ignoreUnused (press);
}
