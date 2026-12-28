#include "ReferenceComparisonController.h"
#include "ReferenceMetricSeriesCache.h"
#include <algorithm>

namespace hypha::reference_audition
{
ReferenceComparisonController::ReferenceComparisonController (juce::File root, SelectionGate callback,
    SelectionGate blindCallback, StateChanged stateChangedIn, ExternalStates externalIn, StateChanged selectionReady, bool deferInitialMedia)
    : gate (std::move (callback)), versionBlindGate (std::move (blindCallback)), externalStates (std::move (externalIn)),
      stateChanged(std::move(stateChangedIn)),
      version (root, [this] (bool active) { return admit (1, active); }, true, {}, selectionReady, deferInitialMedia),
      check (root, [this] (bool active) { return admit (2, active); }, false, {}, selectionReady, deferInitialMedia),
      reference (root, [this] (bool active) { return admit (3, active); }, false, {}, selectionReady, deferInitialMedia),
      targets (stateChanged, [this] (bool selected) { reference.setDataOnlySelection (selected); },
               juce::Time::getMillisecondCounterHiRes,
               [this] (const juce::StringArray& ids, std::uint64_t epoch) {
                   const juce::ScopedLock transaction (targetChoiceLock);
                   const auto current = targets.snapshot();
                   if (current.restoreEpoch != epoch) return;
                   juce::StringArray present;
                   for (const auto& id : ids) if (current.collection.find (id)) present.add (id);
                   showNewTargets (present, current);
               }),
      visual ([this] {
          const auto slot = viewedSlot.load (std::memory_order_acquire);
          auto binding = slotController (slot).visualBinding();
          binding.boardRole = slot == 2 ? KIRIN_REF_BOARD_ROLE_C : slot == 1 ? KIRIN_REF_BOARD_ROLE_V : 0u;
          if (slot != 1)  // V の図は A の窓を使わない
              binding.aDisplayWindowBlocks = visualPreferences->aWindows().blocksOf (slot, binding.cueLengthBlocks);
          binding.songWanted = slot == 2 && visualPreferences->checkSong();
          return binding;
      },analysis)
{
    metricSeriesCache = std::make_shared<metrics::SeriesCache>();
    check.setMetricSeriesCache (metricSeriesCache);
    reference.setMetricSeriesCache (metricSeriesCache);
    check.prepareSelectionsBeforeReturn();
    check.reportLibraryReceived();  // V と B の id には印が付く。素の id を持つ C が返す
    version.prepareSelectionsBeforeReturn();
    reference.prepareSelectionsBeforeReturn();
    reference.setTrackingEnabled (true);  // B は A の直近 10 秒に追従する
    reference.setSongsOnly (true);        // B は B セットの曲だけを鳴らす（C の Preset に落ちない）
}

ReferenceComparisonController::~ReferenceComparisonController()
{
    setPresented (false);
    aFeed.store (false);
    while (aWriters.load() != 0) juce::Thread::yield();  // Audio Thread が A を渡し終えるまで
    suspendAudition();
    const juce::ScopedLock lock (gateLock); closing = true; blindSlot.close();
    visual.pauseAdmission(); if (gateOwners && gate) gate (false); gateOwners = 0;
    if(blindGuardOwned && versionBlindGate) versionBlindGate(false); blindGuardOwned=false;
}

void ReferenceComparisonController::setPresented (bool active) noexcept
{ presented=active; refreshObservation(); }

bool ReferenceComparisonController::admit (int slot, bool active)
{
    const auto outside = active ? external() : 0;
    const juce::ScopedLock lock (gateLock);
    if (closing) return !active;
    if (active && slot == 3 && targets.snapshot().collection.selected.isNotEmpty()) return false;
    const int bit = 1 << slot;
    if (active)
    {
        if ((gateOwners & bit) != 0) return false;
        // B・C・V が出力を取る最後の段：表で調べてから押さえる（押した・待たせた・戻す・替えた選択のどれも、ここを通る）。
        // VERSION BLIND の V は、始めるときに表を通っている。
        if (! (slot == 1 && blindGuardOwned)
            && output_owner::decide (output_owner::Activity::audition, outside | ownStatesLocked()).refused())
            return false;
        if ((gateOwners & 2) != 0 && !version.canTransferOutputGate()) return false;
        // The granted BLIND owns a provisional V gate; normal C/B keep audio until START commits.
        const bool blindTransfer = slot == 1 && blindGuardOwned;
        if (!blindTransfer && (gateOwners & 4) != 0 && !check.canTransferOutputGate()) return false;
        if (!blindTransfer && (gateOwners & 8) != 0 && !reference.canTransferOutputGate()) return false;
        if (gateOwners == 0)
        {
            if(gate && !gate(true)) return false;
        }
        gateOwners |= bit;
    }
    else if ((gateOwners & bit) != 0)
    {
        gateOwners &= ~bit;
        // VERSION BLIND が終わった後に V が A へ戻し終えたら、ほかの Blind との排他を解く。始めるときに V の通常の試聴が
        // 出力を返すのは Blind の途中（aInputPaused）なので、解かない。
        if (slot == 1 && blindGuardOwned && ! aInputPaused) releaseVersionBlindGuard();
        if (gateOwners == 0)
        {
            if (gate) gate (false);
        }
    }
    return true;
}

output_owner::States ReferenceComparisonController::ownStatesLocked() const
{
    return ownOutputStatesRealtime();
}

output_owner::States ReferenceComparisonController::ownOutputStates() const
{
    const juce::ScopedLock lock (gateLock);
    return ownStatesLocked();
}

output_owner::Decision ReferenceComparisonController::outputDecision (output_owner::Activity activity) const
{
    const auto outside = external();
    const juce::ScopedLock lock (gateLock);
    return output_owner::decide (activity, outside | ownStatesLocked());
}

void ReferenceComparisonController::configure (RuntimeIdentity identity, double rate, int channels)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    invalidateBlindWait(); clearPendingAudition();
    {
        const juce::ScopedLock lock (selectionLock);
        ++aWindowEpoch; ++restoreEpoch;
        if (receiverId != identity.runtimeInstanceId && ! pendingSettings) versionId.clear();
        receiverId = identity.runtimeInstanceId;
        versionChosen.store (versionId.isNotEmpty(), std::memory_order_release);
    }
    visual.configure(rate,channels);
    heldA.prepare (rate);
    auto bIdentity = identity;
    bIdentity.runtimeInstanceId += ".version";
    version.configure (bIdentity, rate, channels);
    check.configure (identity, rate, channels);
    auto rIdentity = identity;
    rIdentity.runtimeInstanceId += ".reference";
    reference.configure (rIdentity, rate, channels);
    std::optional<ReferenceComparisonSettings> pending;
    { const juce::ScopedLock lock (selectionLock); configured = true; pending = pendingSettings; }
    if (pending) { pending->targets = targets.snapshot().collection; restoreSettings (*pending); }
    // What the callback remembers of the input is its own. It begins anew with the first block that sees this number,
    // so whatever is written here last, a block after it says again whether the input may be used.
    pendingInputSafety.store (-1, std::memory_order_release);
    inputFormat.fetch_add (1, std::memory_order_acq_rel);
}

ReferenceComparisonSettings ReferenceComparisonController::savedSettings()
{
    const auto b = version.snapshot();
    const juce::ScopedLock lock (selectionLock);
    if (pendingSettings)
    {
        auto saved = *pendingSettings;
        saved.targets = targets.snapshot().collection;
        saved.overlay = visualPreferences->overlay();
        saved.checkSong = visualPreferences->checkSong();
        return saved;
    }
    ReferenceComparisonSettings result;
    result.targets = targets.snapshot().collection;
    result.version = versionId.isEmpty() ? ReferenceChoice {} : version.savedChoice();
    result.versionAuto = versionAuto && versionId.isNotEmpty();
    // A removed Version must not be replaced by a fallback selection on save.
    if (versionId.isNotEmpty() && b.migratedVersionChoice != versionId)
    {
        const auto ids = juce::StringArray::fromTokens (versionId, "/", {});
        if (ids.size() == 3)
        { result.version.presetId = ids[0]; result.version.checkId = ids[1]; result.version.candidateId = ids[2]; }
    }
    result.check = check.savedChoice();
    // Persist the chosen B ID even if a reprepare has temporarily cleared its runtime request.
    result.reference = referenceSongChoiceForTarget (songId);
    result.songSetId = songSetId;
    result.visualView = visualPreferences->get();
    result.aWindows = visualPreferences->aWindows();
    result.overlay = visualPreferences->overlay();
    result.checkSong = visualPreferences->checkSong();
    result.viewedSlot = viewedSlot.load (std::memory_order_acquire);
    result.followA = followA();
    return result;
}

void ReferenceComparisonController::restoreSettings (const ReferenceComparisonSettings& input)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    ReferenceComparisonSettings value = input;
    visualPreferences->set (value.visualView);
    visualPreferences->setOverlay (value.overlay);
    visualPreferences->setCheckSong (value.checkSong);  // 比べる値を覚えた形に戻すだけ
    if (! value.version.valid() || value.version.candidateId.isEmpty()) value.version = {};
    if (! value.check.valid()) value.check = {};
    if (! value.reference.valid() || value.reference.candidateId.isEmpty()) value.reference = {};
    selectA();
    // 流し方は覚えた形に戻すだけ（鳴らし始めない。R-12）。
    followMode.store (value.followA, std::memory_order_release);
    check.setFollowA (value.followA); reference.setFollowA (value.followA);  // selectA の後：鳴っている役は無い
    targets.restore (value.targets);
    bool apply = false;
    {
        const juce::ScopedLock lock (selectionLock);
        visualPreferences->setAWindows (value.aWindows);
        ++restoreEpoch;
        ++aWindowEpoch;
        versionId = value.version.candidateId.isEmpty() ? juce::String {} : value.version.target();
        versionAuto = value.versionAuto && versionId.isNotEmpty();
        versionChosen.store (versionId.isNotEmpty(), std::memory_order_release);
        viewedSlot.store (value.viewedSlot == 1 || value.viewedSlot == 3 ? value.viewedSlot : 2, std::memory_order_release);
        songId = value.reference.candidateId.isEmpty() ? juce::String {} : value.reference.target();
        songSetId = value.songSetId;
        apply = configured;
        pendingSettings = apply ? std::optional<ReferenceComparisonSettings> {} : value;
    }
    // 2026-10-04：A の取り込みはやめた（見比べは生の表示だけ）。古い版が DAW の曲に保存した取り込みと
    // 以前の Balance の表示の状態は読まない（ReferenceComparisonSettings が読み飛ばす）。次の保存で消える。
    if (apply) { version.restoreChoice (value.version); check.restoreChoice (value.check); reference.restoreChoice (value.reference); }
}

bool ReferenceComparisonController::trialActive() const
{
    return version.snapshot().blindPhase != BlindPhase::inactive;
}
RuntimeV2Controller& ReferenceComparisonController::viewed() noexcept
{
    return slotController (viewedSlot.load (std::memory_order_acquire));
}
Snapshot ReferenceComparisonController::snapshot()
{
    const auto b = version.snapshot(), c = check.snapshot(), r = reference.snapshot();
    ensureReferenceSong (r);
    requestSongPreload (r);
    const juce::ScopedLock lock (selectionLock);
    const auto slot = viewedSlot.load (std::memory_order_acquire);
    auto result = slot == 1 ? b : slot == 3 ? r : c;
    result.heldAttenuationDb = heldA.targetDb(); result.watchAReturning = heldA.returning();
    result.visualTimeline = visual.snapshot();
    result.visualPreferences = visualPreferences;
    result.aWindowTarget = { slot, aWindowEpoch };
    result.referenceRestoreEpoch = restoreEpoch;
    result.startIntent = startOwner.view(); result.watchCrossRoleWaiting = result.startIntent.id != 0
        && crossRoleRequest.load (std::memory_order_acquire) == result.startIntent.id;
    copyExpiredCrossRole (result);
    result.referenceSafetyEpoch = blindSafetyEpoch.load (std::memory_order_acquire);
    result.offlineRenderEpoch = offlineRenderEpoch.load (std::memory_order_acquire);
    const auto editor = referenceEditorGeneration.load (std::memory_order_acquire);
    result.referenceEditorEpoch = (editor & 1u) != 0 ? editor : 0;
    const auto viewedMap = slotController (slot).visualBinding();
    const auto versionMap = version.visualBinding();
    std::int64_t visualPosition = 0;
    if (viewedMap.aligned && !viewedMap.hidden && viewedMap.hostPositionValid && viewedMap.hostRate > 0
        && viewedMap.mapPosition (viewedMap.hostPosition, visualPosition))
        result.visualPositionSeconds = double (visualPosition) / viewedMap.hostRate;
    result.cuePlayheadSeconds = viewedMap.cuePlayheadSeconds;  // C の画面の Cue の時間軸
    if (viewedMap.hidden || !viewedMap.aligned
        || (result.visualTimeline && result.visualTimeline->binding.key != viewedMap.key))
    {
        // 旧役と組にした値は外し、独立した A のスペクトル・帯・指紋だけを残す。
        if (result.visualTimeline && result.visualTimeline->hasAData())
        {
            auto aOnly = std::make_shared<VisualTimeline> (*result.visualTimeline);
            aOnly->binding = {}; aOnly->bins.clear(); aOnly->hop = 0;
            aOnly->pairedObserving = false;
            aOnly->aPairKirin.reset(); aOnly->vPairKirin.reset();
            aOnly->aPairTicks.reset(); aOnly->vPairTicks.reset(); aOnly->pairTickChannels = 0;
            result.visualTimeline = std::shared_ptr<const VisualTimeline> (std::move (aOnly));
        }
        else result.visualTimeline.reset();
    }
    if (slot == 2 && viewedMap.boardGainQualified && !viewedMap.hidden && result.visualTimeline && result.visualTimeline->binding.key == viewedMap.key)
        result.referenceWatchMeters = visual.watchMeters (*result.visualTimeline);
    result.separateComparisons = true;
    result.comparisonSlot = slot;
    result.followA = followA();  // B と C で 1 つの選択（見ている役の値は手のずらしと曲の外だけ）
    result.audibleComparisonSlot = b.bSelected ? 1 : c.bSelected ? 2 : r.bSelected ? 3 : 0;
    result.bSelected = result.audibleComparisonSlot != 0;
    result.checkSelection = std::make_shared<const Snapshot> (c);
    result.versionSelection = std::make_shared<const Snapshot> (b);
    result.versions = b.versions;
    result.adoptedVersions = b.adoptedVersions;
    result.switchingSlot = switchSlot.load (std::memory_order_acquire);
    result.versionAuto = versionAuto;
    result.selectedVersionId = b.migratedVersionChoice == versionId && versionId.isNotEmpty()
        ? b.presetId + "/" + b.checkId + "/" + b.candidateId : versionId;
    // A matching ID alone can describe an older request for the same Version.
    // Keep legitimate worker revalidation fail-closed. A playback request still checks its own binding.
    result.versionReady = versionId.isNotEmpty() && b.sourceKind == "work_version"
        && result.selectedVersionId == b.presetId + "/" + b.checkId + "/" + b.candidateId
        && b.state == RuntimeState::ready && b.auditionBuffered && !b.selectionRetargeting
        && !b.sourceRefused && b.selectionGeneration == version.requestedGeneration();
    result.checkReady = c.state == RuntimeState::ready && c.auditionBuffered && !c.sourceRefused;
    // B（REF）。選んだ曲が公開され、音の準備ができていれば押してすぐ鳴る。
    result.referenceSelection = std::make_shared<const Snapshot> (r);
    result.songSets = r.songSets;
    result.songSetsIssue = r.songSetsIssue;
    result.librarySkipped = r.librarySkipped;
    result.libraryPreparation = r.libraryPreparation;
    result.selectedSongId = songId;
    result.renderedComparisonSlot = outputSlot();
    if (result.renderedComparisonSlot == 3 && r.bSelected && ! r.songSwitchSettling)
        result.audibleSongId = r.presetId + "/" + r.checkId + "/" + r.candidateId;
    result.selectedSongSetId = std::any_of (r.songSets.begin(), r.songSets.end(), [this] (const auto& set) { return set.id == songSetId; })
        ? songSetId : r.songSets.empty() ? juce::String {} : r.songSets.front().id;
    const bool songPublished = songId.isNotEmpty() && r.presetId + "/" + r.checkId + "/" + r.candidateId == songId;
    result.referenceReady = songPublished && r.state == RuntimeState::ready && r.auditionBuffered && !r.sourceRefused;
    result.referenceArmable = songPublished && r.playbackIdentity.isNotEmpty() && r.blindPhase == BlindPhase::inactive;
    appendPendingAudition (result, versionMap, slot == 2 ? viewedMap : check.visualBinding());
    const bool bufferedBlind = b.bSelected && b.sourceKind == "work_version" && b.state == RuntimeState::ready
        && result.selectedVersionId == b.presetId + "/" + b.checkId + "/" + b.candidateId
        && b.auditionPages == AuditionPageState::ready && version.normalSwapSession (b.selectionGeneration);
    result.blindEligible = slot == 1 && (result.versionReady || bufferedBlind) && b.blindEligible;
    if (slot == 1 && versionId.isEmpty())
    {
        result.state = RuntimeState::waiting;
        result.rejectionCode = "reference_version_unselected";
        result.blindEligible = false;
    }
    // Match the LU/metric zero-role precedence exactly. Only that role may admit
    // native metric work; its selected song completes before its set background job.
    const bool songChosen = songId.isNotEmpty() && r.candidateId.isNotEmpty();
    const bool checkChosen = c.candidateId.isNotEmpty();
    const auto audible = result.audibleComparisonSlot;
    const int priority = audible == 3 && songChosen ? 3 : audible == 2 && checkChosen ? 2
        : slot == 3 && songChosen ? 3 : slot == 2 && checkChosen ? 2 : songChosen ? 3 : checkChosen ? 2 : 0;
    const bool metricEnabled = metricObservationRequested.load (std::memory_order_acquire);
    const auto priorityKey = juce::String (metricEnabled ? priority : 0) + "\n" + result.selectedSongSetId;
    if (priorityKey != metricPriorityKey) { metricPriorityKey = priorityKey; ++metricPriorityGeneration; }
    check.setMetricContext (metricEnabled && priority == 2, result.selectedSongSetId, metricPriorityGeneration);
    reference.setMetricContext (metricEnabled && priority == 3, result.selectedSongSetId, metricPriorityGeneration);
    // Re-read only the active role after setting the context, so old-set bands
    // cannot leak through a snapshot made just before this set/role change.
    if (priority == 2) result.checkSelection = std::make_shared<const Snapshot> (check.snapshot());
    if (priority == 3) result.referenceSelection = std::make_shared<const Snapshot> (reference.snapshot());
    return result;
}
// V の Version を選ぶ。V が鳴っていた（戻る保留・押した後の待ちを含む）なら、新しい Version が公開され次第、
// 新しい MATCH で V のまま鳴らす。ほかの役（B・C）は止めない。
// automatic（V の自動特定の AUTO）は、V を選んでいないときに V の選択だけを替える。V が鳴っている・戻る保留・
// 押した後の待ちがあるときは何もしない（利用者の選択を崩さない）。
bool ReferenceComparisonController::selectVersion (const juce::String& id, bool automatic)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    if (trialActive()) return false;
    if (automatic)
    {
        if (version.hasOutputPath() || normalOutputSlot.load (std::memory_order_acquire) == 1
            || pendingSlot() == 1) return false;
        const juce::ScopedLock lock (selectionLock);
        if (versionId.isNotEmpty() && ! versionAuto) return false;  // 利用者が選んだ Version は替えない
    }
    const bool heard = ! automatic && heardBeforeChange (1); if (! version.selectLibraryVersion (id, automatic)) return false;
    { const juce::ScopedLock lock (selectionLock); versionId = id; versionAuto = automatic; }
    versionChosen.store (id.isNotEmpty(), std::memory_order_release);
    if (!automatic) { invalidateBlindWait(); continueAfterSwitch (1, heard); }
    setPresented (true);
    return true;
}
// C の選択（CHECK SET・Check・曲・Cue）。C だけを替える：C が鳴っていた（戻る保留・押した後の待ちを含む）
// なら、新しい選択が公開され次第、新しい MATCH で C のまま鳴らす。ほかの役（B・V）は止めない。
// V を見ているとき（V の画面の CHECK SET は C と共用）は V の画面のまま。ほかは C の画面にする。
bool ReferenceComparisonController::selectCheckRole (const std::function<bool()>& apply)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    if (trialActive()) return false;
    const auto before = check.requestedGeneration(); const bool heard = heardBeforeChange (2);
    if (! apply()) return false;
   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    if (beforeCheckCommit) beforeCheckCommit();
   #endif
    if (viewedSlot.load (std::memory_order_acquire) != 1) viewedSlot.store (2, std::memory_order_release);
    // 同じ選択（世代が進まない）は鳴らしたまま。Kirin OS の準備を待つ CHECK SET は C を止めて手放す。
    const auto after = check.requestedGeneration();
    if (after != before) check.setFollowOffsetSeconds (0.0);  // C の曲・Cue が替われば手のずらしは 0
    if (after != before) continueAfterSwitch (2, heard);
    else if (check.snapshot().presetSelectionStatus == "pending") continueAfterSwitch (2, heard, false);
    return true;
}
bool ReferenceComparisonController::selectPreset (const juce::String& id)
{ return selectCheckRole ([&] { return check.selectPreset (id); }); }
bool ReferenceComparisonController::selectCheck (const juce::String& id)
{ return selectCheckRole ([&] { return id.containsChar ('/') ? check.selectLibraryCheck (id) : check.selectCheck (id); }); }
bool ReferenceComparisonController::selectCandidate (const juce::String& id, const juce::String& expectedRevision)
{ return selectCheckRole ([&] { return check.selectCandidate (id, expectedRevision); }); }
bool ReferenceComparisonController::selectCue (const juce::String& id)
{ return selectCheckRole ([&] { return check.selectCue (id); }); }
void ReferenceComparisonController::showNewTargets (const juce::StringArray& ids, const TargetSnapshot& current)
{
    if (ids.isEmpty()) return;
    const auto source = reference.snapshot();
    juce::String selectedSet;
    { const juce::ScopedLock lock (selectionLock); selectedSet = songSetId; }
    const auto found = std::find_if (source.songSets.begin(), source.songSets.end(), [&selectedSet] (const auto& set) { return set.id == selectedSet; });
    const auto chosen = found != source.songSets.end() ? found : source.songSets.begin();
    juce::StringArray initial;
    if (chosen != source.songSets.end()) for (const auto& song : chosen->songs) initial.add (song.id);
    for (const auto& target : current.collection.items) initial.add (target.id);
    visualPreferences->showNewTargets (ids, initial);
}
bool ReferenceComparisonController::makeTarget (std::uint64_t restoreEpoch)
{
    if (trialActive()) return false;
    std::uint64_t epoch = 0;
    {
        const juce::ScopedLock transaction (targetChoiceLock);
        epoch = targets.snapshot().restoreEpoch;
        if (restoreEpoch != 0 && restoreEpoch != epoch) return false;
    }
    const auto timeline = visual.snapshot();
    auto target = timeline ? targetFromA (*timeline) : MeasuredTarget {};
    const auto id = target.id;
   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    if (beforeMakePublish) beforeMakePublish();
   #endif
    const juce::ScopedLock transaction (targetChoiceLock);
    if (trialActive()) return false;
    if (! targets.add (std::move (target), epoch)) return false;
    if (const auto current = targets.snapshot(); current.collection.find (id)) showNewTargets ({ id }, current);
    return selectVisualSlot (3);
}
bool ReferenceComparisonController::chooseTarget (const juce::String& id, std::uint64_t restoreEpoch)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    if (trialActive() || ! targets.select (id, restoreEpoch)) return false;
    reference.invalidateMatchOffer();
    reference.selectA(); // A target has no audio; stop a B audition or pending B start.
    if (normalOutputSlot.load (std::memory_order_acquire) == 3 || pendingSlot() == 3) selectA();
    {
        const juce::ScopedLock lock (selectionLock);
        if (pendingAudition.view.slot == 3) clearPendingAudition();
    }
    selectVisualSlot (3);
    if (stateChanged) stateChanged();
    return true;
}
bool ReferenceComparisonController::removeTarget (const juce::String& id, std::uint64_t restoreEpoch)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    if (trialActive() || ! targets.remove (id, restoreEpoch)) return false;
    visualPreferences->forgetTarget (id);
    return true;
}
bool ReferenceComparisonController::selectVisualSlot (int slot)
{
    const juce::ScopedLock transaction (targetChoiceLock);
    if ((slot != 1 && slot != 2 && slot != 3) || trialActive()) return false;
    if (slot != 1) invalidateBlindWait();
    {
        const juce::ScopedLock lock (selectionLock);
        if (viewedSlot.exchange (slot, std::memory_order_acq_rel) != slot) ++aWindowEpoch;
    }
    if (stateChanged) stateChanged();
    return true;
}
void ReferenceComparisonController::advanceAWindowEpoch()
{
    const juce::ScopedLock lock (selectionLock);
    ++aWindowEpoch;
}
bool ReferenceComparisonController::aWindowTargetCurrent (AWindowTarget target) const
{
    return (target.slot == 2 || target.slot == 3) && target.slot == viewedSlot.load (std::memory_order_acquire)
        && target.epoch == aWindowEpoch;
}
// trialActive は selectionLock の外で見る（Blind が始まるなら世代が進むので、中の確かめが断る）。
bool ReferenceComparisonController::selectAWindow (AWindowTarget target, AWindowChoice choice, int seconds)
{
    if (trialActive() || (choice == AWindowChoice::custom && ! validAWindowSeconds (seconds))
        || (choice != AWindowChoice::custom && std::find (aWindowOptions.begin(), aWindowOptions.end(), choice) == aWindowOptions.end())) return false;
    bool changed = false;
    {
        const juce::ScopedLock lock (selectionLock);
        if (! aWindowTargetCurrent (target)) return false;
        changed = visualPreferences->setAWindow (target.slot, choice, seconds);
    }
    if (changed && stateChanged) stateChanged();
    return true;
}
bool ReferenceComparisonController::setOverlay (const BalanceOverlay& value)
{
    if (visualPreferences->overlay() == value) return false;
    visualPreferences->setOverlay (value);
    if (stateChanged) stateChanged();  // the host learns the project changed (it asks to save)
    return true;
}
bool ReferenceComparisonController::setCheckSong (bool song)
{
    if (visualPreferences->checkSong() == song) return false;
    visualPreferences->setCheckSong (song);
    if (stateChanged) stateChanged();  // the host learns the project changed (it asks to save)
    return true;
}
bool ReferenceComparisonController::resetAWindow (AWindowTarget target)
{
    if (trialActive()) return false;
    const juce::ScopedLock lock (selectionLock);
    if (! aWindowTargetCurrent (target)) return false;
    visual.resetAWindow();
    return true;
}
bool ReferenceComparisonController::retryPresetSelection() { return check.retryPresetSelection(); }
bool ReferenceComparisonController::retryCandidatePreparation() { return viewed().retryCandidatePreparation(); }
bool ReferenceComparisonController::requestRecovery() { return viewed().requestRecovery(); }
}
