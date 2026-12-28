#include "ReferenceObservationTestHook.h"
#include "ReferenceComparisonController.h"
#include <cmath>

namespace hypha::reference_audition
{
namespace
{
using Stage = PendingAuditionView::Stage;

bool replacementForPress (const AudioPages& bank, std::uint64_t open, const RuntimeSource* source)
{
    const auto reader = bank.tryOpenedPinnedSource();
    if (!reader || reader->openGeneration != open || &reader->owner->receipt() != source
        || reader->owner->hasPrivateCopy() || !reader->owner->openedDevice()) return false;
    if (bank.needsReplacement()) return true;
    const auto& prior = *reader->owner->openedDevice();
    const auto next = revision_detail::service().readVerifiedDevice (*source);
    return next && next->authority == prior.authority && next->generation > prior.generation;
}

// 位置が音源の外のときの理由のコード。FOLLOW A（B・C）は曲の終わりの後・頭より前を分けて言う。
juce::String outsideReason (const Snapshot& state)
{
    return state.followOutside > 0 ? "reference_follow_past_end"
         : state.followOutside < 0 ? "reference_follow_before_start" : "reference_position_outside_source";
}
}

void ReferenceComparisonController::clearPendingAudition()
{
    const juce::ScopedLock lock (selectionLock);
    startOwner.end (activePendingIntent.exchange (0, std::memory_order_acq_rel));
    version.setQueuedContentObservationEnabled (false);
    pendingAudition = {};
    rememberedPress = {}; loweredUnheard.reset(); refusedAside = {};
}

bool ReferenceComparisonController::pendingAuditionNeedsService() const
{
    return startView().kind == ReferenceStartIntent::Kind::versionBlind || preparingCheck() || preparingReference() || activePendingIntent.load (std::memory_order_acquire) != 0 || resumeWanted()
        || offlineRenderSeen.load (std::memory_order_acquire) || blindSessionOpen.load (std::memory_order_acquire)
        || version.explicitAReturnPending() || check.explicitAReturnPending() || reference.explicitAReturnPending();
}

int ReferenceComparisonController::pendingSlot() const
{
    if (startView().kind == ReferenceStartIntent::Kind::versionBlind) return 1;
    if (preparingCheck()) return 2;
    if (preparingReference()) return 3;
    const juce::ScopedLock lock (selectionLock);
    return activePendingIntent.load (std::memory_order_acquire) != 0 ? pendingAudition.view.slot : 0;
}

void ReferenceComparisonController::appendPendingAudition (
    Snapshot& state, const VisualBinding& b, const VisualBinding& c) const
{
    // snapshot() already holds selectionLock. A prepared identity need not be audible yet.
    state.pendingAudition = pendingAudition.view;
    state.refusedAside = refusedAside;
    for (auto* answer : { &state.pendingAudition, &state.refusedAside })
        if (answer->answersRefusal())
        {
            const auto& role = answer->slot == 1 ? state.versionSelection : answer->slot == 2 ? state.checkSelection : state.referenceSelection;
            answer->follow (role->sourceRefused || role->lookRefused, role->refusalMark);
        }
    state.pendingAudition.intentId = activePendingIntent.load (std::memory_order_acquire);
    const auto& versionState = *state.versionSelection;
    const auto chosen = versionState.presetId + "/" + versionState.checkId + "/" + versionState.candidateId;
    state.versionArmable = b.source != nullptr && state.selectedVersionId.isNotEmpty()
        && state.selectedVersionId == chosen && versionState.playbackIdentity.isNotEmpty()
        && versionState.blindPhase == BlindPhase::inactive;
    state.checkArmable = c.source != nullptr && !c.hidden && state.checkSelection->playbackIdentity.isNotEmpty();
}

bool ReferenceComparisonController::requestAuditionOnce (int slot, double loudness, double peak)
{
    if (slot == 3 && targets.snapshot().collection.selected.isNotEmpty()) return false;
    if ((slot != 1 && slot != 2 && slot != 3) || outputDecision (output_owner::Activity::audition).refused()) return false;
    serviceRefusals(); if (! waitedPressStands (slot)) return false;
    const auto& role = slotController (slot);
    // Another song was chosen and is not published yet: the press is for that one, never for the one still shown.
    const auto first = role.snapshot(); KIRIN_REFERENCE_PRESS_STEP_FOR_TEST (firstLooked);
    if (role.requestedGeneration() != first.selectionGeneration)
        return (slot == 3 ? preparingReference() : slot == 1 ? preparingVersion() : preparingCheck()) ? ! trialActive() : waitWhilePreparing (slot, loudness, peak, true);
    // Once for this press: refused is its answer, also when the next look finds the file allowed again. It holds no wait.
    if (const bool stands = role.readRefused(); stands || lookRefuses (slot, first)) { refusePress (slot, stands ? sourceReadBlocked : sourceReadInterrupted); return false; }
    if (slot == 2 && preparingCheck()) return selectC (loudness, peak);
    if (slot == 1 && version.snapshot().rejectionCode == versionLevelUnavailable)
    {
        selectA();
        const juce::ScopedLock lock (selectionLock);
        pendingAudition.view = { slot, Stage::sourceLevelUnavailable };
        return false;
    }
    const auto met = refusalsMet[static_cast<size_t> (slot)];
    const auto safety = pendingSafetyEpoch.load (std::memory_order_acquire);
    const auto queue = [&] (const auto&... press)
    { return queueAudition (slot, safety, loudness, peak, press...) || (refusedInStart (slot, met), false); };
    KIRIN_REFERENCE_PRESS_STEP_FOR_TEST (pressLooks);
    const auto state = snapshot();
    KIRIN_REFERENCE_PRESS_STEP_FOR_TEST (pressLooked);
    // Every look taken for this press counts, also when the next one finds the file allowed again.
    if (const auto& looked = slot == 1 ? state.versionSelection : slot == 2 ? state.checkSelection : state.referenceSelection;
        looked && lookRefuses (slot, *looked)) { (void) refusedInStart (slot, met); return false; }
    const auto binding = role.visualBinding();
    if (slot == 1 && !version.outputSelected())
    {
        const auto bank = version.readVersionBankBinding();
        if (bank.bank && replacementForPress (*bank.bank, bank.open, binding.source.get()))
            return queue (&bank, state.versionSelection->selectionGeneration);
    }
    if (binding.source) {
        // 確かめ直しの間の押しも、押した時の A を持って待つ（FOLLOW A の曲の外で押した時、鳴り始める時の A で合わせない）。
        const auto pressed = slot == 1 ? state.versionSelection : slot == 2 ? state.checkSelection : state.referenceSelection;
        const auto failure = RuntimeV2SourceRepository (juce::File {}).verifySourceRevision (*binding.source);
        if (failure == sourceReadBlocked) { refusePress (slot, failure); return false; }
        if (failure.isNotEmpty())
        {
            if (! pressed || pressed->playbackIdentity.isEmpty()) return false;
            if (queueAudition (slot, safety, loudness, peak, nullptr, 0, pressed->playbackIdentity)) return true;
            // 確かめ直しの公開と重なると、曲の識別が一瞬空になる。同じ選択・同じ曲のままなら、押しを捨てず待たせる。
            const auto now = role.snapshot().playbackIdentity;
            return ! refusedInStart (slot, met) && role.requestedGeneration() == pressed->selectionGeneration
                && (now.isEmpty() || now == pressed->playbackIdentity) && waitWhilePreparing (slot, loudness, peak);
        }
    }
    // C は A の音量が何も無いときだけ待たせる（A のまま。待ちの上限を超えたら理由を出す）。A の直近が Cue の長さに
    // 足りないあいだは、今ある A で合わせて鳴らし、たまったら合わせ直す（KirinHyphaEditor::serviceReferenceRematch）。
    const bool waitForLevel = slot == 2 && state.checkSelection != nullptr && state.checkReady
        && state.checkSelection->comparisonMode == "loudness_match" && ! std::isfinite (loudness);
    // A を下げている途中（承認・bypass の後）は鳴らし始めない（下げ終わる前に鳴ると一瞬大きく聴こえる）。待たせる。
    if (state.transportPlaying && ! waitForLevel && heldA.settled() && approvedStartBegins (slot))
    {
        if (slot == 1 ? selectB (loudness, peak) : slot == 2 ? selectC (loudness, peak) : selectRef (loudness, peak))
            return true;
        return ! refusedInStart (slot, met) && waitWhilePreparing (slot, loudness, peak);
    }
    return queueAudition (slot, safety, loudness, peak) || (! refusedInStart (slot, met) && waitWhilePreparing (slot, loudness, peak));
}

// 押した役を待たせる（止まっている・A の音量を待つ・A を下げている途中）。再生で、準備でき次第鳴らす。
bool ReferenceComparisonController::queueAudition (int slot, std::uint64_t safety, double loudness, double peak,
    const RuntimeV2Controller::VersionBankBinding* pressedBank, std::uint64_t selection, const juce::String& expectedPlayback)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    if (slot == 3 && targets.snapshot().collection.selected.isNotEmpty()) return false;
    KIRIN_REFERENCE_PRESS_STEP_FOR_TEST (queueLooks);
    const auto state = snapshot();
    KIRIN_REFERENCE_PRESS_STEP_FOR_TEST (queueLooked);
    if (trialActive()
        || !(slot == 1 ? state.versionArmable : slot == 2 ? state.checkArmable : state.referenceArmable)) return false;
    { const juce::ScopedLock lock (gateLock); if (localBlindOwned || blindGuardOwned) return false; }
    const auto& selected = slot == 1 ? *state.versionSelection : slot == 2 ? *state.checkSelection : *state.referenceSelection;
    const auto identity = selected.playbackIdentity;
    if (identity.isEmpty() || (expectedPlayback.isNotEmpty() && identity != expectedPlayback)
        || ((pressedBank || selection != 0) && selected.selectionGeneration != selection)) return false;
    // The look that names the song also says whether macOS refuses it. Then nothing waits, and nothing is let go.
    if (slotController (slot).startMayNotBegin()) return false;
    if (lookRefuses (slot, selected)) return false;
    PendingIntent next;
    if (slot == 1)
    {
        next.pressBank = pressedBank ? *pressedBank : version.readVersionBankBinding();
        next.pressSelection = state.versionSelection->selectionGeneration;
    }
    selectA();
    next.identity = identity; next.safetyEpoch = safety;
    next.view = { slot, Stage::play };
    // FOLLOW A で曲の外で押した：押した時の A で合わせる（決めるのは押した時）。
    if (slotController (slot).snapshot().followOutside != 0) { next.pressLoudness = loudness; next.pressPeak = peak; }
    { const juce::ScopedLock lock (selectionLock);
      if (next.pressBank.bank)
      {
          next.pressTicket = version.normalSelectionTicket();
          next.pressAuditionEpoch = version.auditionEpoch.load (std::memory_order_acquire);
          if (!bindReplacementPress (next) && pressedBank) return false;
      }
      if (!recordAuditionIntent (next)) return false;
      pendingAudition = std::move (next);
      version.setQueuedContentObservationEnabled (slot == 1);
      activePendingIntent.store (pendingAudition.intentId, std::memory_order_release); }
    return true;
}

bool ReferenceComparisonController::bindReplacementPress (PendingIntent& intent)
{
    const juce::ScopedLock state (version.stateLock);
    const juce::ScopedLock mapping (version.mappingWriteLock);
    const auto& bank = intent.pressBank;
    if (!bank.bank || version.auditionEpoch.load (std::memory_order_acquire) != intent.pressAuditionEpoch
        || version.normalSelectionTicket() != intent.pressTicket || version.failedPress == intent.pressTicket
        || version.requestedSelection.generation != intent.pressSelection
        || version.currentSnapshot.selectionGeneration != intent.pressSelection
        || version.currentSnapshot.playbackIdentity != intent.identity || !version.versionBankStillCurrent (bank)
        || !replacementForPress (*bank.bank, bank.open, version.publishedSource.get())) return false;
    bank.bank->noteReplacement (bank.open);
    version.pressGeneration = intent.startGeneration = intent.pressTicket;
    version.pressRestoresHeld = intent.resume;
    return true;
}

// 再生中に押した役が今は切り替えられないが、準備が自動で進むとき（選択の公開待ち・音源の確認・読み込み・
// 位置合わせ・A の音量待ち）は、押した役を待たせる。選択を替えた直後と同じ切替の続き（armResume が新しい公開を
// 待って待ちを立てる）で、準備でき次第新しい MATCH で鳴らす。待ちの上限は画面が見張る。待っても変わらない
// もの（MATCH の上限超え・音源の音量が無い・Cue の外・失敗）は断って理由を出す（2026-10-03）。
bool ReferenceComparisonController::waitWhilePreparing (int slot, double loudness, double peak, bool forNextSong)
{
    if (trialActive()) return false;
    { const juce::ScopedLock lock (gateLock); if (localBlindOwned || blindGuardOwned) return false; }
    auto& target = slotController (slot);
    const auto now = target.snapshot();
    // FOLLOW A で A の位置が曲の外：押したことを覚えて待ち、A の位置が曲に入れば鳴らす（理由は待ちの文が言う）。
    // Pressed for a song that was not published: `now` is about the one before it, or it has come in this very moment.
    // Either way the press waits, and starts as soon as the chosen one can.
    const bool choosing = forNextSong || target.requestedGeneration() != now.selectionGeneration;
    if (lookRefuses (slot, now)) // also of a song that came in this very moment: what sounds goes on
    { refusePress (slot, target.readRefused() ? sourceReadBlocked : sourceReadInterrupted, true); return false; }
    if (! choosing && now.auditionPages == AuditionPageState::outsideSource && now.followOutside == 0)
    {
        selectA();
        const juce::ScopedLock lock (selectionLock);
        pendingAudition.view = { slot, Stage::startFailed, outsideReason (now) };
        return false;
    }
    const bool settles = choosing ? now.state != RuntimeState::disconnected
        : now.matchFailure != MatchFailure::sourceLevelUnavailable && ! now.auditionOutsideCue
        && now.state != RuntimeState::rejected && now.state != RuntimeState::disconnected
        && (now.state == RuntimeState::verifying
            || (now.state == RuntimeState::ready && ! now.auditionBuffered)
            || (now.state == RuntimeState::waiting
                && (now.rejectionCode == "reference_alignment_waiting_for_content"
                    || now.rejectionCode == "reference_alignment_ambiguous"
                    || now.rejectionCode == "reference_alignment_source_unavailable"
                    || now.rejectionCode == "reference_source_read_failed"
                    || now.rejectionCode == "reference_source_revalidating"
                    || now.rejectionCode == "reference_source_cache_full"
                    || now.rejectionCode == "reference_source_copy_failed"))
            || now.matchFailure == MatchFailure::liveLevelUnavailable || now.followOutside != 0);
    if (! settles) return false;
    selectA();
    {
        const juce::ScopedLock lock (selectionLock);
        switchGeneration = target.requestedGeneration();
        // FOLLOW A で曲の外で押した：押した時の A を覚え、A の位置が曲に入って鳴らす時にそれで合わせる。
        // 選んだ曲がまだ公開されていないときは、外かどうかはその曲が決める（armResume）。
        if (choosing ? slot != 1 && followA() : now.followOutside != 0)
            rememberedPress = { slot, switchGeneration, loudness, peak, choosing };
    }
    switchSlot.store (slot, std::memory_order_release);
    normalOutputSlot.store (slot, std::memory_order_release);
    return true;
}

void ReferenceComparisonController::servicePendingAudition (double loudness, double peak, bool callbackLive, double nowSeconds, int askedFor)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    if (!callbackLive)
        for (auto* role : { &version, &check, &reference }) role->retireExplicitAReturn();
    serviceRefusals();
    if (pendingSlot() == 3 && targets.snapshot().collection.selected.isNotEmpty()) { selectA(); return; }
    // A was measured over the window of the one role that waited when it was asked for (a waiting BLIND asks for V's).
    // Another role waits by now: the value is not its own, and the next look measures for it.
    const int measuredFor = pendingSlot();
    if (askedFor >= 0 && askedFor != measuredFor) return;
    if (callbackLive && measuredFor == 2 && preparingCheck() && check.awaitingPreparedLevel()) check.supplyPreparedLevel (loudness, peak);
    if (callbackLive && measuredFor == 3 && preparingReference() && reference.awaitingPreparedLevel()) reference.supplyPreparedLevel (loudness, peak);
    reconcileVersionBlindSession();
    reconcileOutputMark();
    settleSwitchBack();
    if (offlineRenderSeen.exchange (false, std::memory_order_acq_rel)) forgetHeldAudition();
    if (serviceBlindIntent (loudness, peak, callbackLive)) return;
    if (activePendingIntent.load (std::memory_order_acquire) == 0 && !armResume()) return;
    PendingIntent intent;
    { const juce::ScopedLock lock (selectionLock); intent = pendingAudition; }
    if (!intent.view.waiting() || activePendingIntent.load (std::memory_order_acquire) != intent.intentId) return;
    auto& target = slotController (intent.view.slot);
    const auto state = target.snapshot();
    const auto publish = [&] (Stage stage, bool sawPlayback = false, const juce::String& reason = {})
    {
        const juce::ScopedLock lock (selectionLock);
        if (pendingAudition.intentId == intent.intentId)
        {
            pendingAudition.view.stage = stage;
            // Hosts can keep callbacks alive while stopped. Source revalidation must not
            // turn that heartbeat into playback and cancel the queued choice next time.
            pendingAudition.sawPlayback |= sawPlayback && state.transportPlaying;
            pendingAudition.view.reasonCode = reason;
            if (reason != "reference_page_waiting" && reason != "reference_page_wait_slow")
                pendingAudition.pageWaitSince = -1.0;
            if (!pendingAudition.view.waiting())
            {
                auto expected = intent.intentId; if (activePendingIntent.compare_exchange_strong (expected, 0)) startOwner.end (intent.intentId);
                version.setQueuedContentObservationEnabled (false);
                if (intent.switching)
                {
                    auto slot = intent.view.slot;
                    switchSlot.compare_exchange_strong (slot, 0, std::memory_order_acq_rel);
                }
            }
        }
    };
    const auto pageWait = [&]
    {
        double since = nowSeconds;
        {
            const juce::ScopedLock lock (selectionLock);
            if (pendingAudition.intentId != intent.intentId) return;
            if (pendingAudition.pageWaitSince < 0.0 || nowSeconds < pendingAudition.pageWaitSince)
                pendingAudition.pageWaitSince = nowSeconds;
            since = pendingAudition.pageWaitSince;
        }
        publish (Stage::checking, callbackLive, nowSeconds - since >= PendingAuditionView::pageNoticeSeconds
            ? "reference_page_wait_slow" : "reference_page_waiting");
    };
    // 戻す控えが消えた（ライブラリが公開を引っ込めた）なら、同じ音が戻っても鳴らさない。音源が変わったと言う。
    if (intent.resume && ! target.hasHeldSelection())
    {
        if (intent.view.slot == 1 && version.versionReattachWaiting())
            clearPendingAudition(); // Clear only the stale reader reservation.
        else { dropResume(); publish (Stage::sourceChanged, true, state.rejectionCode); }
        return;
    }
    const auto inputSafety = pendingInputSafety.load (std::memory_order_acquire);
    if (intent.safetyEpoch != pendingSafetyEpoch.load (std::memory_order_acquire)
        || (intent.sawPlayback && (!state.transportPlaying || !callbackLive))
        || (state.transportPlaying && inputSafety == 0)
        || trialActive())
    {
        // 戻す選択と選択の替えは、停止・bypass のあいだ待つだけ（取り消さず鳴らさない）。オフライン書き出しは forgetHeldAudition で忘れる（仕様 A）。
        if ((intent.resume || intent.switching) && !trialActive())
        {
            // Observe the epoch after its BLIND-safety companion was published.
            const auto resumedEpoch = pendingSafetyEpoch.load (std::memory_order_acquire);
            const auto identity = startIdentity (intent.view.slot);
            const juce::ScopedLock lock (selectionLock);
            if (pendingAudition.intentId == intent.intentId && state.playbackIdentity == intent.identity
                && startOwner.renewAuditionSafety (intent.intentId, identity))
            {
                pendingAudition.safetyEpoch = resumedEpoch;
                pendingAudition.sawPlayback = false;
                pendingAudition.view.stage = Stage::play;
                pendingAudition.view.reasonCode.clear();
                pendingAudition.pageWaitSince = -1.0;
            }
            return;
        }
        publish (Stage::safetyChanged); return;
    }
    const auto binding = target.visualBinding();
    const auto sourceFailure = state.state != RuntimeState::ready || ! binding.source ? juce::String {}
        : RuntimeV2SourceRepository (juce::File {}).verifySourceRevision (*binding.source);
    if (sourceFailure == sourceReadBlocked || state.sourceRefused || state.lookRefused) { endRefusedWaits (intent.view.slot, target.requestedGeneration()); return; }
    if (state.state == RuntimeState::rejected || state.state == RuntimeState::disconnected
        || (state.playbackIdentity.isNotEmpty() && state.playbackIdentity != intent.identity)
        || (intent.switching && state.selectionGeneration != intent.pressSelection))
    { if (intent.resume || intent.switching) dropResume();
      publish (Stage::sourceChanged, false, state.rejectionCode.isNotEmpty() ? state.rejectionCode : "reference_selection_changed"); return; }
    if (intent.view.slot == 1 && state.rejectionCode == versionLevelUnavailable)
    {
        if (intent.resume || intent.switching) dropResume();
        publish (Stage::sourceLevelUnavailable, callbackLive);
        return;
    }
    const bool revalidating = sourceFailure.isNotEmpty();
    if (intent.pressBank.bank)
    {
        const juce::ScopedLock lock (selectionLock);
        if (pendingAudition.intentId != intent.intentId || activePendingIntent.load() != intent.intentId) return;
        if (bindReplacementPress (pendingAudition)) intent.startGeneration = pendingAudition.startGeneration;
    }
    const auto* resumePositionReason = intent.view.slot == 1 && intent.resume && callbackLive && state.transportPlaying
        ? target.versionResumePositionReason() : nullptr;
    if (intent.view.slot == 1 && intent.startGeneration && target.currentPages().needsReplacement())
    {
        bool failed;
        {
            const juce::ScopedLock lock (target.stateLock);
            failed = target.failedPress == intent.startGeneration
                || target.normalSelectionTicket() != intent.startGeneration;
        }
        if (failed)
        {
            if (intent.resume) dropResume();
            publish (Stage::startFailed, callbackLive, "reference_audio_read_failed");
        }
        else if (!intent.resume && !intent.switching && state.auditionPages == AuditionPageState::outsideSource)
            publish (Stage::startFailed, callbackLive, outsideReason (state));
        else if (!state.transportPlaying) publish (Stage::play);
        else if (revalidating || !callbackLive || !state.transportPositionValid || inputSafety != 1) publish (Stage::checking, callbackLive);
        else if (resumePositionReason) publish (Stage::checking, callbackLive, resumePositionReason);
        else pageWait();
        return;
    }
    if (resumePositionReason)
    { publish (Stage::checking, callbackLive, resumePositionReason); return; }
    if (revalidating || state.auditionPages == AuditionPageState::sourceUnavailable) // still being checked: its real reason, no audio
    { publish (Stage::checking, callbackLive, "reference_source_revalidating"); return; }
    if (state.auditionPages == AuditionPageState::outsideSource || state.auditionPages == AuditionPageState::readFailed)
    {
        // 停止の後に同じ V へ戻る自動の戻し（resume）は、再生位置が版の範囲外でも捨てない。範囲外のあいだは A のまま
        // 待ち（確かめた写像で範囲外の位置は鳴らさない）、範囲内に入れば押し直し無しで戻す（1.1.53 と同じ）。
        // 利用者が押した初回と選択の替えは、確かめた写像の上で範囲外なら今までどおり理由を出して断る。
        // FOLLOW A の曲の外も、押して待っている FOLLOW A の役も同じ：A のまま理由を言って待ち、曲の中へ戻れば押し直し無しで戻す。
        if ((intent.resume || state.followOutside != 0) && state.auditionPages == AuditionPageState::outsideSource)
        { publish (state.transportPlaying ? Stage::checking : Stage::play, callbackLive,
                   state.followOutside != 0 ? outsideReason (state) : juce::String {}); return; }
        if (intent.resume || intent.switching) dropResume();
        publish (state.auditionPages == AuditionPageState::outsideSource ? Stage::startFailed : Stage::sourceChanged,
                 callbackLive, state.auditionPages == AuditionPageState::outsideSource
                     ? outsideReason (state) : juce::String ("reference_audio_read_failed"));
        return;
    }
    if (!state.transportPlaying) { publish (Stage::play); return; }
    if (!callbackLive || inputSafety != 1
        || !state.transportPositionValid || state.state != RuntimeState::ready || !binding.source)
    { publish (Stage::checking, callbackLive); return; }
    if (!state.auditionBuffered)
    {
        if (state.auditionPages == AuditionPageState::waiting) pageWait(); else publish (Stage::checking, callbackLive);
        return;
    }
    // 曲の外で押して覚えた役は、押した時の A で合わせる（読めていなければ鳴らす時の A）。
    if (std::isfinite (intent.pressLoudness)) loudness = intent.pressLoudness;
    if (std::isfinite (intent.pressPeak)) peak = intent.pressPeak;
    if (!intent.resume && intent.view.slot != 1 && ((state.comparisonMode == "loudness_match" && !std::isfinite (loudness))
        || (state.comparisonMode == "peak_match" && !std::isfinite (peak))))
    { publish (Stage::level, true); return; }
    // A を下げ終わってから鳴らす。承認の前から鳴っていた役は、出力を返し終えてから。
    if (! heldA.settled() || ! approvedStartBegins (intent.view.slot)) { publish (Stage::checking, true); return; }
    // Pin the runtime generation across gain preparation and transient page waits, also when a publication
    // changes after this snapshot. A, a source change or reconfiguration invalidates it before publication.
    // Manual and queued selection share the same no-fallback MATCH policy.
    // 待つあいだに別の比較・Record が始まった（表が断る）なら鳴らさず、理由を出す。戻す控えと選択の替えも手放す。
    if (outputDecision (output_owner::Activity::audition).refused())
    { if (intent.resume || intent.switching) dropResume(); publish (Stage::startFailed, true); return; }
    // Keep the same attempt and explicit intent until activation or cancellation.
    std::uint64_t generation = intent.startGeneration;
    {
        const juce::ScopedLock lock (selectionLock);
        if (activePendingIntent.load (std::memory_order_acquire) != intent.intentId) return;
        if (generation == 0) pendingAudition.startGeneration = generation = target.normalSelectionTicket();
    }
    using SI = ReferenceStartIntent;
    const auto who = startIdentity (intent.view.slot);
    {
        const juce::ScopedLock lock (selectionLock);
        if (startOwner.view().id != intent.intentId
            || startOwner.prepare ({who, true, callbackLive, state.transportPlaying, state.transportPositionValid,
                true, state.auditionBuffered, true}) != intent.intentId)
        {
            if (startOwner.view().id != intent.intentId) publish (Stage::safetyChanged);
            return;
        }
    }
    using Result = RuntimeV2Controller::StartResult;
    const auto result = intent.resume ? target.resumeHeldResult (generation, intent.identity)
        : target.startB (loudness, peak, generation, intent.identity);
    if (result != Result::started) // refused since it was looked at above, by whoever of the role saw it
    { if (target.readRefused() || target.startMetRefusal()) endRefusedWaits (intent.view.slot, target.requestedGeneration()); else serviceRefusals(); }
    if (activePendingIntent.load (std::memory_order_acquire) != intent.intentId) return;
    const auto after = startIdentity (intent.view.slot);
    {
        const juce::ScopedLock lock (selectionLock);
        const bool committed = startOwner.complete (intent.intentId,
            result == Result::started ? SI::Result::started : result == Result::preparing
                ? SI::Result::retryPages : SI::Result::refused, {}, after);
        if (!committed && result == Result::started)
        {
            target.selectA (false);
            publish (Stage::safetyChanged); return;
        }
    }
    if (result == Result::preparing)
    {
        if (target.snapshot().auditionPages == AuditionPageState::waiting) pageWait();
        else publish (Stage::checking, true);
        return;
    }
    if (result == Result::stale)
    { if (intent.resume || intent.switching) dropResume(); publish (Stage::sourceChanged, true); return; }
    if (intent.resume)
    {
        // 戻せなかった（ページの読み込み待ちなど）ときは、次の周期にもう一度戻そうとする。
        if (result != Result::started) { dropResume(); publish (Stage::startFailed, true); return; }
        normalOutputSlot.store (intent.view.slot, std::memory_order_release);
        publish (Stage::none, true);
        return;
    }
    if (result != Result::started)
    {
        const auto failure = target.snapshot().matchFailure;
        if (intent.switching) dropResume();  // 新しい MATCH ができない：選択を手放して理由を出す（R-28）
        publish (failure == MatchFailure::sourceLevelUnavailable ? Stage::sourceLevelUnavailable : Stage::startFailed, true);
        return;
    }
    normalOutputSlot.store (intent.view.slot, std::memory_order_release);
    publish (Stage::none, true);
}
}
