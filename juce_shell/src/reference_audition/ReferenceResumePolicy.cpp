#include "ReferenceComparisonController.h"

namespace hypha::reference_audition
{
namespace
{
// Published, and there is nothing in it to play: no waiting makes it start.
bool nothingToPlay (const Snapshot& state)
{
    for (const auto* reason : { "reference_selection_unavailable", "reference_version_unselected", "reference_checks_empty",
                                "reference_candidates_empty", "reference_cues_empty", "reference_source_unavailable" })
        if (state.rejectionCode == reason) return true;
    return state.state == RuntimeState::rejected;
}
}

// 停止・シーク後の自動復帰。利用者が B／C／V を選んだまま（normalOutputSlot）で、その音が A に戻って
// いれば、同じ音・同じ gain で戻す保留を立てる。A を押す・試聴が止められる・音が変わると戻さない。
// 選択を替えた役（switchSlot）は、新しい選択が公開されたら新しい MATCH で鳴らす（戻すのではない）。
bool ReferenceComparisonController::resumeWanted() const
{
    const int slot = normalOutputSlot.load (std::memory_order_acquire);
    if (slot < 1 || slot > 3) return false;
    const auto& target = slotController (slot);
    return ! target.hasOutputPath()
        && (target.hasHeldSelection() || switchSlot.load (std::memory_order_acquire) == slot);
}

bool ReferenceComparisonController::armResume()
{
    if (! resumeWanted() || trialActive()) return false;
    const int slot = normalOutputSlot.load (std::memory_order_acquire);
    if (slot < 1 || slot > 3) return false;
    auto& target = slotController (slot);
    PendingIntent next;
    if (switchSlot.load (std::memory_order_acquire) == slot)
    {
        const auto state = target.snapshot();
        std::uint64_t wanted = 0;
        { const juce::ScopedLock lock (selectionLock); wanted = switchGeneration; }
        // An explicit press can target the default B/C before its first successful read.
        if ((slot == 1 && !wanted) || target.requestedGeneration() != wanted || state.selectionGeneration > wanted)
        {
            // A newer publication changes the owner's target, even when it
            // happens to retain the same file. Never start it for an old press.
            auto selected = slot;
            switchSlot.compare_exchange_strong (selected, 0, std::memory_order_acq_rel);
            selected = slot;
            normalOutputSlot.compare_exchange_strong (selected, 0, std::memory_order_acq_rel);
            target.forgetHeldSelection();
            return false;
        }
        if (state.selectionGeneration < wanted) return true;  // まだ新しい選択が公開されていない。timer は回し続ける
        if (nothingToPlay (state)) { dropResume(); return false; }  // 待っても鳴らない（選んだものが消えた・空）
        if (state.playbackIdentity.isEmpty()) return true;     // 準備中
        next.identity = state.playbackIdentity;
        next.pressSelection = wanted;
        next.switching = true;
    }
    else
    {
        next.identity = target.heldPlaybackIdentity();
        if (next.identity.isEmpty()) return false;
        next.resume = true;
    }
    // A stopped V no longer owns a running audition. Bind its pending intent to
    // the same published version so the replacement worker can finish before resume.
    if (slot == 1)
    {
        const juce::ScopedLock state (version.stateLock);
        const juce::ScopedLock mapping (version.mappingWriteLock);
        if (version.currentSnapshot.playbackIdentity == next.identity
            && version.requestedSelection.generation == version.currentSnapshot.selectionGeneration)
        {
            next.pressBank = version.readVersionBankBinding();
            next.pressSelection = version.currentSnapshot.selectionGeneration;
            next.pressTicket = version.normalSelectionTicket();
            next.pressAuditionEpoch = version.auditionEpoch.load (std::memory_order_acquire);
        }
    }
    next.safetyEpoch = pendingSafetyEpoch.load (std::memory_order_acquire);
    next.view = { slot, PendingAuditionView::Stage::play };
    const int followOutside = target.snapshot().followOutside;
    const juce::ScopedLock lock (selectionLock);
    if (activePendingIntent.load (std::memory_order_acquire) != 0) return true;
    if (next.switching && rememberedPress.slot == slot && rememberedPress.generation == switchGeneration
        && (! rememberedPress.ifOutside || followOutside != 0))
    { next.pressLoudness = rememberedPress.loudness; next.pressPeak = rememberedPress.peak; }  // 曲の外で押した時の A
    rememberedPress = {};
    if (!recordAuditionIntent (next)) return false;
    pendingAudition = std::move (next);
    version.setQueuedContentObservationEnabled (slot == 1);
    activePendingIntent.store (pendingAudition.intentId, std::memory_order_release);
    return true;
}

void ReferenceComparisonController::dropResume()
{
    normalOutputSlot.store (0, std::memory_order_release);
    switchSlot.store (0, std::memory_order_release);
    version.forgetHeldSelection();
    check.forgetHeldSelection();
    reference.forgetHeldSelection();
}

// The answer to a refused press ends with the refusal itself or with another choice in that role, not only on the
// screen: the same role refused again later must not bring this one back. Serviced for as long as it is shown.
void ReferenceComparisonController::endAnsweredRefusal()
{
    for (auto* answer : { &pendingAudition.view, &refusedAside })
    {
        int slot = 0;
        { const juce::ScopedLock lock (selectionLock); if (answer->answersRefusal()) slot = answer->slot; }
        if (slot == 0) continue;
        const auto now = slotController (slot).refusalMark();
        const bool stands = slotController (slot).readRefused();
        const juce::ScopedLock lock (selectionLock);
        if (answer->answersRefusal() && answer->slot == slot) answer->follow (stands, now);
    }
}

void ReferenceComparisonController::reconcileOutputMark()
{
    const int marked = normalOutputSlot.load (std::memory_order_acquire);
    for (int slot = 1; slot <= 3; ++slot)
        if (slotController (slot).takeHeldWithdrawn() && marked == slot && activePendingIntent.load (std::memory_order_acquire) == 0
            && switchSlot.load (std::memory_order_acquire) != slot)
        {
            // The end can come before the role has published why.
            const auto reason = slotController (slot).readRefused() ? juce::String (sourceReadBlocked)
                                                                      : slotController (slot).snapshot().rejectionCode;
            const juce::ScopedLock lock (selectionLock);
            pendingAudition = {};
            pendingAudition.view = { slot, PendingAuditionView::Stage::sourceChanged, reason, 0, slotController (slot).refusalMark(), true };
        }
    if (marked < 1 || marked > 3 || switchSlot.load (std::memory_order_acquire) == marked
        || activePendingIntent.load (std::memory_order_acquire) != 0) return;
    const auto& target = slotController (marked);
    if (target.outputSelected() || target.hasOutputPath() || target.hasHeldSelection()) return;
    // Retain the chosen role, without retaining its old reader or authorizing output.
    if (marked == 1 && target.versionReattachWaiting()) return;
    auto expected = marked;
    normalOutputSlot.compare_exchange_strong (expected, 0, std::memory_order_acq_rel);
}

bool ReferenceComparisonController::heardBeforeChange (int slot)
{
    serviceRefusals();  // 断られて終わった役を、鳴っている役と数えない
    reconcileOutputMark();  // 控えも出力も無い役の古い印で、選択の替えを「鳴っている役の替え」と取り違えない
    return normalOutputSlot.load (std::memory_order_acquire) == slot;
}

void ReferenceComparisonController::continueAfterSwitch (int slot, bool heard, bool continues)
{
    bool pendingHere = false;
    {
        const juce::ScopedLock lock (selectionLock);
        pendingHere = activePendingIntent.load (std::memory_order_acquire) != 0 && pendingAudition.view.slot == slot;
    }
    if (pendingHere) clearPendingAudition();
    auto& target = slotController (slot);
    target.forgetHeldSelection();
    if (switchSlot.load (std::memory_order_acquire) == slot) switchSlot.store (0, std::memory_order_release);
    if (! continues)
    {
        auto expected = slot;
        normalOutputSlot.compare_exchange_strong (expected, 0, std::memory_order_acq_rel);
        return;
    }
    if (! pendingHere && ! heard) return;
    { const juce::ScopedLock lock (selectionLock); switchGeneration = target.requestedGeneration(); }
    switchSlot.store (slot, std::memory_order_release);
    normalOutputSlot.store (slot, std::memory_order_release);
}

// 替えている途中で、鳴っている音へ選び直した。替える途中なら鳴っている役は公開より先に A へ戻るので、
// 選択が公開されてもまだ鳴っているなら、それは今の音で、替える物は無い。
void ReferenceComparisonController::settleSwitchBack()
{
    auto slot = switchSlot.load (std::memory_order_acquire);
    if (slot < 1 || slot > 3 || ! slotController (slot).outputSelected()) return;
    std::uint64_t wanted = 0;
    { const juce::ScopedLock lock (selectionLock); wanted = switchGeneration; }
    if ((slot != 1 || wanted != 0) && slotController (slot).requestedGeneration() == wanted
        && slotController (slot).snapshot().selectionGeneration == wanted)
        switchSlot.compare_exchange_strong (slot, 0, std::memory_order_acq_rel);
}

// 仕様 A：鳴っている役はそのまま（利用者が選んで聴いている）。A に戻っている選択と、押した後の待ちを忘れる。
void ReferenceComparisonController::cancelVersionMediaReattach (const void* editor) noexcept
{
    const juce::ScopedLock transaction (targetChoiceLock);
    // A DAW can leave a retired editor hidden or destroy it after opening its successor.
    if (editor != nullptr && presentingEditor != nullptr && presentingEditor != editor) return;
    if (!version.cancelVersionReattach()) return;
    if (pendingSlot() == 1) clearPendingAudition();
    if (!version.outputSelected())
    {
        int slot = 1;
        normalOutputSlot.compare_exchange_strong (slot, 0, std::memory_order_acq_rel);
    }
}

bool ReferenceComparisonController::cancelPendingVersion (std::uint64_t intentId, const juce::String& identity, std::uint64_t selectedGeneration)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    const juce::ScopedLock lock (selectionLock);
    if (identity.isEmpty() || activePendingIntent.load (std::memory_order_acquire) != intentId) return false;
    if (intentId == 0)
    {
        const auto slot = normalOutputSlot.load (std::memory_order_acquire);
        if (slot > 1 || check.hasCurrentOutputClaim() || reference.hasCurrentOutputClaim() || resumeWanted()) return false;
        if (!version.hasCurrentOutputClaim()) return true;
        const auto current = version.snapshot();
        if (slot != 1 || current.blindPhase != BlindPhase::inactive || current.playbackIdentity != identity
            || selectedGeneration == 0 || current.selectionGeneration != selectedGeneration
            || version.requestedGeneration() != selectedGeneration) return false;
        // Missing stop callback: cancel the exact stale V with no return fade,
        // so the first new host block is A even if it arrives after END.
        version.selectA (false);
        version.forgetHeldSelection();
        normalOutputSlot.store (0, std::memory_order_release);
        switchSlot.store (0, std::memory_order_release);
        return true;
    }
    if (pendingAudition.view.slot != 1 || pendingAudition.intentId != intentId
        || pendingAudition.identity != identity) return false;
    if (pendingAudition.switching)
    {
        if (switchSlot.load (std::memory_order_acquire) != 1
            || normalOutputSlot.load (std::memory_order_acquire) != 1 || version.hasOutputPath()
            || pendingAudition.pressSelection == 0 || pendingAudition.pressSelection != switchGeneration
            || version.requestedGeneration() != switchGeneration) return false;
        switchSlot.store (0, std::memory_order_release);
        normalOutputSlot.store (0, std::memory_order_release);
        version.forgetHeldSelection();
    }
    else if (pendingAudition.resume)
    {
        if (version.hasOutputPath() || version.heldPlaybackIdentity() != identity
            || normalOutputSlot.load (std::memory_order_acquire) != 1) return false;
        // The stop left a held V. Transfer only this identity's resume; otherwise
        // normal Watch service would enqueue it again after Blind END.
        normalOutputSlot.store (0, std::memory_order_release);
        version.forgetHeldSelection();
    }
    clearPendingAudition();
    return true;
}

void ReferenceComparisonController::forgetHeldAudition()
{
    clearPendingAudition();
    switchSlot.store (0, std::memory_order_release);
    version.forgetHeldSelection();
    check.forgetHeldSelection();
    reference.forgetHeldSelection();
    const int slot = normalOutputSlot.load (std::memory_order_acquire);
    if (slot < 1 || slot > 3 || ! slotController (slot).outputSelected())
        normalOutputSlot.store (0, std::memory_order_release);
}
}
