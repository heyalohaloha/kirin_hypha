#include "ReferenceComparisonController.h"
#include "ReferenceObservationTestHook.h"
#include <algorithm>
#include <cmath>

namespace hypha::reference_audition
{
bool ReferenceComparisonController::selectB (double loudness, double peak) noexcept
{
    // The audible V still belongs to the old Version while its replacement prepares.
    if (preparingVersion()) return ! trialActive();
    return trialActive() || ! snapshot().versionReady ? notReadyToStart (1) : startRole (1, loudness, peak);
}
bool ReferenceComparisonController::selectC (double loudness, double peak, const juce::String& expectedPlayback) noexcept
{
    const juce::ScopedLock transaction (targetChoiceLock);
    // The audible C still belongs to the old selection while its replacement prepares.
    if (preparingCheck()) return ! trialActive();
    return trialActive() || ! snapshot().checkReady ? notReadyToStart (2) : startRole (2, loudness, peak, expectedPlayback);
}
// B（REF）。B セットの曲を、A の直近 10 秒に追従する gain で鳴らす。
bool ReferenceComparisonController::selectRef (double loudness, double peak) noexcept
{
    const juce::ScopedLock transaction (targetChoiceLock);
    if (targets.snapshot().collection.selected.isNotEmpty()) return false;
    if (preparingReference()) return ! trialActive();
    return trialActive() || ! snapshot().referenceReady ? notReadyToStart (3) : startRole (3, loudness, peak);
}
void ReferenceComparisonController::selectA (bool allowFade, bool explicitPress) noexcept
{
    const juce::ScopedLock transaction (targetChoiceLock);
    invalidateBlindWait(); clearPendingAudition(); dropResume();
    version.selectA (allowFade, explicitPress); check.selectA (allowFade, explicitPress); reference.selectA (allowFade, explicitPress);
}

void ReferenceComparisonController::setFollowA (bool follow, double loudness, double peak) noexcept
{
    { const juce::ScopedLock transaction (targetChoiceLock); serviceRefusals(); } // a refused song is no choice to restart
    followMode.store (follow, std::memory_order_release);
    for (const int slot : { 2, 3 })
    {
        auto& role = slotController (slot);
        const bool chosen = normalOutputSlot.load (std::memory_order_acquire) == slot;
        const bool continued = role.setFollowA (follow, loudness, peak);
        // 新しい流し方で合わせられずに A へ戻した役と、止めている間の戻し（前の gain は捨てた）は、新しい MATCH で鳴らし直す。
        if (chosen && (! continued || ! role.outputSelected())) restartWithNewMatch (slot);
    }
    if (stateChanged) stateChanged();
}

void ReferenceComparisonController::restartWithNewMatch (int slot)
{
    bool pendingHere = false;
    {
        const juce::ScopedLock lock (selectionLock);
        pendingHere = activePendingIntent.load (std::memory_order_acquire) != 0 && pendingAudition.view.slot == slot;
    }
    if (pendingHere) clearPendingAudition();
    auto& role = slotController (slot);
    role.forgetHeldSelection();
    { const juce::ScopedLock lock (selectionLock); switchGeneration = role.requestedGeneration(); }
    switchSlot.store (slot, std::memory_order_release);
    normalOutputSlot.store (slot, std::memory_order_release);
}

bool ReferenceComparisonController::nudgeFollowOffset (int slot, double seconds) noexcept
{
    if ((slot != 2 && slot != 3) || ! followA() || trialActive()) return false;
    auto& role = slotController (slot);
    role.setFollowOffsetSeconds (role.followOffsetSeconds() + seconds);
    return true;
}

bool ReferenceComparisonController::resetFollowOffset (int slot) noexcept
{
    if (slot != 2 && slot != 3) return false;
    slotController (slot).setFollowOffsetSeconds (0.0);
    return true;
}

namespace
{
// The song the user has chosen for the role: until it is prepared, the snapshot is still about the one before it.
juce::String chosenSong (const RuntimeV2Controller& role, const Snapshot& now)
{
    const auto chosen = now.selectionGeneration == role.requestedGeneration()
        ? ReferenceChoice { now.presetId, now.checkId, now.candidateId, {} } : role.savedChoice();
    return chosen.candidateId.isEmpty() ? juce::String() : chosen.target();
}
}

WaitedPress ReferenceComparisonController::pressNow (int slot)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    if (slot < 1 || slot > 3) return {};
    serviceRefusals();
    const auto& role = slotController (slot);
    const auto now = role.snapshot();
    const auto selection = role.requestedGeneration();
    if (const bool stands = now.selectionGeneration == selection && role.readRefused(); stands || lookRefuses (slot, now))
    {
        // The answer; a press that is refused does not wait for later. Allowed again at once, it is still said: nothing played.
        refusePress (slot, stands ? sourceReadBlocked : sourceReadInterrupted, ! role.outputSelected());
        WaitedPress answered;
        answered.refused = true;
        return answered;
    }
    if (waitedPress) return *waitedPress; // it has to wait once more: still the same press
    { const juce::ScopedLock lock (selectionLock); forgetAnswers (slot); }
    return { now.selectionGeneration == selection ? now.playbackIdentity : juce::String(), chosenSong (role, now), selection,
             refusalsMet[static_cast<size_t> (slot)], false };
}

void ReferenceComparisonController::answerWaitedPress (std::optional<WaitedPress> press)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    waitedPress = std::move (press);
}

// A press that waited elsewhere counts from the moment it was made: a refusal met or another song chosen since then was
// the answer. It starts nothing, and the reason is said.
bool ReferenceComparisonController::waitedPressStands (int slot)
{
    const auto waited = std::exchange (waitedPress, {});
    if (! waited) return true;
    const auto& role = slotController (slot);
    const auto now = role.snapshot(); KIRIN_REFERENCE_PRESS_STEP_FOR_TEST (waitedLooked);
    const auto song = chosenSong (role, now);
    const bool prepared = now.selectionGeneration == role.requestedGeneration() && now.playbackIdentity.isNotEmpty();
    const bool same = (waited->selection == role.requestedGeneration() || (song.isNotEmpty() && song == waited->choice))
        && (! prepared || waited->playbackIdentity.isEmpty() || waited->playbackIdentity == now.playbackIdentity);
    if (waited->refused) return false; // it had its answer
    const bool refused = waited->refusals != refusalsMet[static_cast<size_t> (slot)] || (same && lookRefuses (slot, now));
    if (! refused && same) return true;
    if (refused) refusePress (slot, role.readRefused() ? sourceReadBlocked : sourceReadInterrupted, true);
    else answerPress (slot, "reference_selection_changed", false);
    return false;
}

// A, and why the press did not play.
void ReferenceComparisonController::answerPress (int slot, const juce::String& reason, bool endedWait, bool blind)
{
    const auto before = snapshotAnswer();
    selectA();
    sayWhy (slot, reason, endedWait, blind, before);
}

PendingAuditionView ReferenceComparisonController::snapshotAnswer() const
{ const juce::ScopedLock lock (selectionLock); return pendingAudition.view; }

// The same refusal may be answered twice by one press: what it ended is not forgotten by the second answer.
void ReferenceComparisonController::sayWhy (int slot, const juce::String& reason, bool endedWait, bool blind, const PendingAuditionView& before)
{
    const juce::ScopedLock lock (selectionLock);
    const auto mark = slotController (slot).refusalMark();
    pendingAudition = {}; refusedAside = {};
    pendingAudition.view = { slot, PendingAuditionView::Stage::sourceChanged, reason, 0, mark, endedWait || before.ended (slot, mark, blind), blind };
}

// macOS refuses the song that was pressed. Another role that sounds or waits has a song that can be read, and the song
// of this role itself goes on while only the last look was refused: then the reason is said beside it. Otherwise A.
void ReferenceComparisonController::refusePress (int slot, const juce::String& reason, bool endedWait, bool blind)
{
    auto& role = slotController (slot);
    role.takeHeldWithdrawn(); // the same end, told once
    endedWait = endedWait || reason == sourceReadInterrupted; // over already: said until the next press, or the press would end in silence
    reconcileOutputMark();
    const int chosen = normalOutputSlot.load (std::memory_order_acquire);
    const bool sounds = role.outputSelected() && ! role.sourceRefused();
    const auto mark = role.refusalMark();
    {
        const juce::ScopedLock lock (selectionLock);
        const int waiting = activePendingIntent.load (std::memory_order_acquire) != 0 ? pendingAudition.view.slot : 0;
        if (waiting != slot && (sounds || waiting != 0 || (chosen != 0 && chosen != slot)))
        {
            refusedAside = { slot, PendingAuditionView::Stage::sourceChanged, reason, 0, mark, endedWait || refusedAside.ended (slot, mark, blind), blind };
            return;
        }
    }
    const auto lowered = unheardLowering (slot);
    answerPress (slot, reason, endedWait, blind); // the role has let go first: its gain counts on the lowered A
    if (lowered) undoLowering (*lowered);
}

// The approval to lower A for the song the role has now, while that song has not sounded.
std::optional<ReferenceComparisonController::Lowered> ReferenceComparisonController::unheardLowering (int slot) const
{
    const auto& role = slotController (slot);
    const auto choice = role.requestedGeneration(), heard = role.bAudibleConfirmations.load (std::memory_order_acquire);
    const juce::ScopedLock lock (selectionLock);
    const bool unheard = loweredUnheard && loweredUnheard->slot == slot && loweredUnheard->choice == choice
        && (! loweredUnheard->begun || loweredUnheard->heard == heard);
    return unheard ? loweredUnheard : std::nullopt;
}

void ReferenceComparisonController::undoLowering (const Lowered& lowered)
{
    // Heard in the meantime: from there on A comes up as it always does, after the role is out of the output (RETURN).
    // The first block may be on its way at this moment, so the audio thread asks once more when it starts to raise A.
    const auto& confirmations = slotController (lowered.slot).bAudibleConfirmations;
    if (lowered.begun && confirmations.load (std::memory_order_acquire) != lowered.heard) return;
    heldA.restore (lowered.before, lowered.begun ? &confirmations : nullptr, lowered.heard);
    for (auto* each : { &version, &check, &reference }) each->setHeldAttenuation (heldA.targetDb());
}

// 押した役が替わったら、離れた役の手のずらしを 0 に戻す（曲が替わったときは役が自分で戻す）。
bool ReferenceComparisonController::requestAudition (int slot, double loudness, double peak)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    if (slot < 1 || slot > 3 || startView().kind == ReferenceStartIntent::Kind::versionBlind) return false;
    // Pressed again before it has sounded: the approval to lower A for it stays with the new wait, and goes with a refusal.
    auto lowered = unheardLowering (slot);
    const auto met = refusalsMet[static_cast<size_t> (slot)];
    approvedHeard = slotController (slot).bAudibleConfirmations.load (std::memory_order_acquire);
    // What the role meets from here on answers this press. A refusal that an earlier press met is over.
    slotController (slot).startRefused.store (false, std::memory_order_release);
    const bool done = requestAuditionOnce (slot, loudness, peak);
    if (lowered && ! lowered->begun && slotController (slot).outputSelected()) { lowered->begun = true; lowered->heard = approvedHeard; } // with this press
    if (! done)
    {
        // The role goes on, and so does the level it was matched to.
        if (lowered && slotController (slot).outputSelected()) { const juce::ScopedLock lock (selectionLock); loweredUnheard = lowered; }
        else if (lowered && (refusalsMet[static_cast<size_t> (slot)] != met || slotController (slot).readRefused()
                              || slotController (slot).startMetRefusal())) undoLowering (*lowered);
        return false;
    }
    if (lowered && slotController (slot).requestedGeneration() == lowered->choice)
    { const juce::ScopedLock lock (selectionLock); loweredUnheard = lowered; }
    if (const auto left = followRole.exchange (slot, std::memory_order_acq_rel); left != slot && (left == 2 || left == 3))
        resetFollowOffset (left);
    return true;
}

// 2026-10-03（R-12）：上限で届かない役を、承認して A を差だけ下げて合わせる（参照は元の音量）。
// 下げ終わってから、押したのと同じ待ちで鳴らす（再生中でも止まっていても）。深くするだけで、浅くするのは RETURN。
// 下げるのは利用者が承認した量（承認のボタンに出した量）。鳴らす待ちを立てられなければ下げない。
LowerAApproval ReferenceComparisonController::approveLowerAAndPlay (const LowerAOffer& offer)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    const int slot = offer.slot;
    const double approvedDb = offer.db;
    if (slot == 3 && targets.snapshot().collection.selected.isNotEmpty()) return LowerAApproval::stale;
    if (! offer.valid() || ! std::isfinite (approvedDb) || trialActive()) return LowerAApproval::refused;
    if (outputDecision (output_owner::Activity::lowerA).refused()) return LowerAApproval::postInUse;
    // 申し出は、その役の今の音・選択・MATCH の失敗に対するものだけを受ける（別の役・古い申し出・押し直した後は断る）。
    auto& role = slotController (slot);
    serviceRefusals();
    const auto offered = role.snapshot();
    if (offered.sourceRefused || offered.lookRefused) // nothing would play: A keeps its level, and the press is answered with the reason
    { refusePress (slot, sourceReadBlocked); return LowerAApproval::refused; }
    if (offered.selectionRetargeting || offered.matchFailure != MatchFailure::ceilingExceeded
        || offered.playbackIdentity != offer.playbackIdentity
        || offered.selectionGeneration != offer.selectionGeneration || offered.matchFailureSerial != offer.failureSerial)
        return LowerAApproval::stale;
    const auto unavailable = std::numeric_limits<double>::quiet_NaN();
    const auto earlier = unheardLowering (slot);
    role.startRefused.store (false, std::memory_order_release);
    const auto met = refusalsMet[static_cast<size_t> (slot)];
    Lowered lowered { slot, offer.selectionGeneration }; // not begun: the role may still be sounding what it had
    if (!queueAudition (slot, pendingSafetyEpoch.load (std::memory_order_acquire), unavailable, unavailable,
                        nullptr, offer.selectionGeneration, offer.playbackIdentity))
    { (void) refusedInStart (slot, met); return LowerAApproval::refused; }
    // Pending playback uses the same transaction lock and still waits for the
    // attenuation ramp. A rejected or obsolete request never changes A.
    lowered.before = heldA.targetDb();
    if (earlier) lowered.before = earlier->before; // approved once more for the same song before it sounded
    heldA.hold (approvedDb);
    { const juce::ScopedLock lock (selectionLock); loweredUnheard = lowered; }
    for (auto* each : { &version, &check, &reference }) each->setHeldAttenuation (heldA.targetDb());
    return LowerAApproval::lowered;
}

// A role met a refusal and is back at A. Whatever waited for that song in the comparison ends here, all of it and in this
// one place: the press, the start kept for the DAW, BLIND's start, and A's level lowered for it. A song chosen since is
// another one and goes on. Called under targetChoiceLock.
void ReferenceComparisonController::endRefusedWaits (int slot, std::uint64_t choice)
{
    auto& role = slotController (slot);
    if (role.requestedGeneration() != choice) return;
    ++refusalsMet[static_cast<size_t> (slot)];
    const juce::String reason (role.readRefused() ? sourceReadBlocked : sourceReadInterrupted);
    const auto view = startView();
    const bool blindWaits = slot == 1 && view.kind == ReferenceStartIntent::Kind::versionBlind
        && view.phase != ReferenceStartIntent::Phase::running;
    const bool chosen = normalOutputSlot.load (std::memory_order_acquire) == slot || switchSlot.load (std::memory_order_acquire) == slot;
    bool waits = false;
    {
        const juce::ScopedLock lock (selectionLock);
        waits = activePendingIntent.load (std::memory_order_acquire) != 0 && pendingAudition.view.slot == slot;
    }
    if (blindWaits) invalidateBlindWait(); // V was to take over from C or B once BLIND begins: they go on
    if (waits || chosen || blindWaits) refusePress (slot, reason, true, blindWaits);
}

// A start did not begin because somebody of the role had met a refusal: an answer, not a wait.
bool ReferenceComparisonController::refusedInStart (int slot, int refusalsBefore)
{
    serviceRefusals();
    const bool now = slotController (slot).readRefused();
    if (! now && ! slotController (slot).startMetRefusal() && refusalsMet[static_cast<size_t> (slot)] == refusalsBefore) return false;
    refusePress (slot, now ? sourceReadBlocked : sourceReadInterrupted, true);
    return true;
}

// Serviced for as long as the comparison lives, also when nothing waits: a refusal is met while it stands.
void ReferenceComparisonController::serviceRefusals()
{
    const juce::ScopedLock transaction (targetChoiceLock);
    for (int slot = 1; slot <= 3; ++slot)
        if (const auto refused = slotController (slot).takeRefusal()) endRefusedWaits (slot, *refused);
    endAnsweredRefusal();
    // The song was heard after all while its approval was being undone: A stays lowered, and the roles know by how much.
    if (heldA.takeKept()) for (auto* role : { &version, &check, &reference }) role->setHeldAttenuation (heldA.targetDb());
}

// RETURN：鳴っている役を止めてから A を通常の音量へ（0.5 秒で上げる）。役の gain は下げた A に合わせてあり、
// そのまま上げると上限を超えるので、先に止める。上げ始めるのは、役が出力を返した後（Audio Thread が決める）。
// 下げた量で合わせた戻す保留も忘れる。
void ReferenceComparisonController::returnAToNormalLevel()
{
    selectA();
    forgetHeldAudition();
    heldA.requestReturn();
    for (auto* role : { &version, &check, &reference }) role->setHeldAttenuation (0.0);
}
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
bool ReferenceComparisonController::startBlind (double loudness, double peak, std::uint64_t expectedWindowEpoch,
    std::uint64_t expectedOfflineEpoch, std::pair<int, int>* rejection) noexcept
{
    const auto result = tryStartBlind (loudness, peak, expectedWindowEpoch, expectedOfflineEpoch);
    if (rejection) *rejection = {static_cast<int> (result.result), static_cast<int> (result.runtimeStage)};
    return result.result == BlindStartResult::started;
}

#endif
ReferenceComparisonController::BlindStartOutcome ReferenceComparisonController::tryStartBlind (
    double loudness, double peak, std::uint64_t expectedWindowEpoch, std::uint64_t expectedOfflineEpoch,
    ReferenceBlindApproval approval, bool transfer) noexcept
{
    using RS = BlindStartResult;
    const juce::ScopedLock transaction (targetChoiceLock);
    const auto state = snapshot();
    if (expectedWindowEpoch != 0 && (state.aWindowTarget.slot != 1
        || state.aWindowTarget.epoch != expectedWindowEpoch)) return { RS::staleRequest };
    if (expectedOfflineEpoch != 0 && state.offlineRenderEpoch != expectedOfflineEpoch) return { RS::unsafe };
    if (trialActive()) return { RS::busy };
    const auto& v = state.versionSelection ? *state.versionSelection : state;
    using Stage = RuntimeV2Controller::BlindRejectStage;
    if (lookRefuses (1, v)) return { RS::runtimeRejected, {}, Stage::sourceRead }; // the look that would start it was refused
    if (expectedWindowEpoch != 0)
    {
        if (!v.transportPlaying) return { RS::waitStopped };
        if (!v.transportPositionValid) return { RS::waitPosition };
        if (v.auditionPages == AuditionPageState::outsideSource) return { RS::waitOutside };
    }
    if (!(state.versionReady || state.blindEligible))
    {
        const auto pages = state.versionSelection ? state.versionSelection->auditionPages : state.auditionPages;
        if (pages == AuditionPageState::mappingUnstable || pages == AuditionPageState::waiting)
            return { RS::waitForPages };
        return { RS::notReady };
    }
    const bool retainV = transfer && version.outputSelected();
    if (!beginBlindGuard()) return { RS::deniedOutput };
    if (expectedOfflineEpoch != 0 && offlineRenderEpoch.load (std::memory_order_acquire) != expectedOfflineEpoch)
    { finishVersionBlindSession (retainV); return { RS::unsafe }; }
    // C/B may yield by their usual return ramp; the already sounding V instead
    // lends its gate and seeds BLIND from its current blend without an A block.
    if (!transfer) { dropResume(); check.suspendAudition(); reference.suspendAudition(); }
    if (!retainV) version.selectA();
    viewedSlot.store (1, std::memory_order_release);
    version.blindOwnerSafety.store (0, std::memory_order_release);
    auto stage = Stage::none;
    if (version.startBlindWithApproval (loudness, approval.valid(), &stage, approval, retainV))
        return { RS::started, version.blind.activeSessionIdentity() };
    finishVersionBlindSession (retainV);
    const auto result = stage == Stage::transport ? RS::waitStopped : stage == Stage::position ? RS::waitPosition
        : stage == Stage::outside ? RS::waitOutside : RS::runtimeRejected;
    return { result, {}, stage };
}
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
bool ReferenceComparisonController::approveBlindLowerAAndStart (double loudness, double peak) noexcept
{
    const auto state = snapshot();
    if (trialActive() || !(state.versionReady || state.blindEligible) || !beginBlindGuard()) return false;
    dropResume(); check.suspendAudition(); reference.suspendAudition(); version.selectA(); viewedSlot.store (1, std::memory_order_release);
    version.blindOwnerSafety.store (0, std::memory_order_release);
    const bool started=version.approveBlindLowerAAndStart(loudness,peak); if(!started) finishVersionBlindSession(); return started;
}
#endif
bool ReferenceComparisonController::selectBlindStimulus (int value) noexcept { return version.selectBlindStimulus (value); }
bool ReferenceComparisonController::answerBlind (int value) noexcept { return version.answerBlind (value); }
bool ReferenceComparisonController::revealBlind() noexcept { return version.revealBlind(); }
// END と、REF を離れる・窓を閉じるとき。中の Blind が無ければ何もしない（聴いている V はそのまま）。
void ReferenceComparisonController::endBlind() noexcept
{
    version.endBlind();
    if (blindSessionOpen.load (std::memory_order_acquire)) finishVersionBlindSession();
}
void ReferenceComparisonController::suspendAudition() noexcept
{
    const juce::ScopedLock transaction (targetChoiceLock);
    invalidateBlindWait(); clearPendingAudition(); dropResume(); version.suspendAudition(); check.suspendAudition(); reference.suspendAudition();
    reconcileVersionBlindSession();  // ライセンスを失ったときは定期の処理がここだけを呼ぶ
}
// The engine is being built for another format. The PCM in hand is of the old one, so every audition ends at once,
// without the usual fade, and no output is granted, not even one already held, until the new format is configured.
void ReferenceComparisonController::holdForFormatChange (bool changing) noexcept
{
    for (auto* role : { &version, &check, &reference }) role->formatHeld.store (changing, std::memory_order_release);
    if (changing) suspendAudition();
}

}

namespace hypha::reference_audition
{
// B の曲を選ぶ。B が鳴っていれば旧曲を鳴らしたまま準備し、新しい PCM と新しい MATCH の gain を一組で渡す。
// 止まっている・戻る保留・押した後の待ちなら、新しい曲が公開され次第、新しい MATCH で B のまま鳴らす。
bool ReferenceComparisonController::selectSong (const juce::String& id, double loudness, double peak)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    if (trialActive()) return false;
    reference.supplyPreparedLevel (loudness, peak);
    const bool heard = heardBeforeChange (3);
    if (! reference.selectLibrarySong (id)) return false;
    targets.select ({});
    bool changed = false;
    { const juce::ScopedLock lock (selectionLock); changed = songId != id; songId = id; }
    if (changed) reference.setFollowOffsetSeconds (0.0);  // 曲が替われば手のずらしは 0（公開を待たない）
    continueAfterSwitch (3, heard);
    if (stateChanged) stateChanged();
    return true;
}

bool ReferenceComparisonController::selectSongSet (const juce::String& id)
{
    {
        const juce::ScopedLock transaction (targetChoiceLock);
        const auto state = reference.snapshot();
        if (std::none_of (state.songSets.begin(), state.songSets.end(), [&] (const auto& set) { return set.id == id; }))
            return false;
        const juce::ScopedLock lock (selectionLock);
        songSetId = id;
    }
    if (stateChanged) stateChanged();
    return true;
}

// B の一覧を見ているあいだ、選んでいる B SET の曲を、今の曲の次から順に押す前に確かめておく。見ていないあいだは渡さない。
void ReferenceComparisonController::requestSongPreload (const Snapshot& r)
{
    std::vector<juce::String> order;
    {
        const juce::ScopedLock lock (selectionLock);
        if (presented.load() && viewedSlot.load (std::memory_order_acquire) == 3)
        {
            const auto set = std::find_if (r.songSets.begin(), r.songSets.end(), [&] (const auto& item) { return item.id == songSetId; });
            const auto* songs = set != r.songSets.end() ? &set->songs : r.songSets.empty() ? nullptr : &r.songSets.front().songs;
            const auto count = songs != nullptr ? songs->size() : size_t { 0 };
            size_t chosen = 0;
            for (size_t index = 0; index < count; ++index) if ((*songs)[index].id == songId) chosen = index;
            for (size_t step = 0; step < count; ++step) order.push_back ((*songs)[(chosen + step) % count].id);
        }
        if (order == songPreloadOrder) return;
        songPreloadOrder = order;
    }
    reference.preloadSongs (std::move (order));
}

// B の曲をまだ選んでいない（初めて）ときは、選んでいる B SET の最初の曲（準備済みを先に）を選んでおく。
// B を押せばすぐ鳴るように、音の準備は前もって進める。選んだ曲が B セットから外れたときは黙って替えない
// （B の画面が「保存した選択が無い / 選び直す」を出す。R-28）。
void ReferenceComparisonController::ensureReferenceSong (const Snapshot& r)
{
    if (r.songSets.empty()) return;
    // This is only a default for an unchosen B. A contended UI poll does not
    // wait for or overwrite an explicit choice, set change, restore or format change.
    const juce::ScopedTryLock transaction (targetChoiceLock);
    if (! transaction.isLocked()) return;
    juce::String setId;
    {
        const juce::ScopedLock lock (selectionLock);
        if (songId.isNotEmpty()) return;
        setId = songSetId;
    }
    const auto current = reference.snapshot();
    if (current.songSets.empty()) return;
    const auto found = std::find_if (current.songSets.begin(), current.songSets.end(), [&] (const auto& set) { return set.id == setId; });
    const auto& set = found != current.songSets.end() ? *found : current.songSets.front();
    const RuntimeSelectionOption* pick = nullptr;
    for (const auto& song : set.songs) if (! song.requiresPreparation) { pick = &song; break; }
    if (pick == nullptr && ! set.songs.empty()) pick = &set.songs.front();
    if (pick == nullptr || ! reference.selectLibrarySong (pick->id)) return;
    const juce::ScopedLock lock (selectionLock);
    songId = pick->id;
}
}
