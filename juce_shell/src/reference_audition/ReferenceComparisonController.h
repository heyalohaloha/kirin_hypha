#pragma once
#include "ReferenceRuntimeV2Controller.h"
#include "ReferenceStartIntent.h"
#include "ReferenceVisualObservation.h"
#include "ReferenceAInputRelay.h"
#include "ReferenceBlindSlot.h"
#include "ReferenceComparisonSettings.h"
#include "ReferenceHeldAttenuation.h"
#include "ReferenceTargetService.h"
#include "ReferenceTargetCapture.h"
#include "../OutputOwnership.h"

#include <deque>
#include <limits>
#include <juce_events/juce_events.h>

namespace hypha::reference_audition
{
// A is the original DAW input. V (slot 1, Version), C (slot 2, Check) and B (slot 3, REF: the
// B set songs) own separate prepared choices, while one shared gate admits only the explicitly
// selected output path. Only one role sounds at a time.
class ReferenceComparisonController final
{
public:
    using SelectionGate = RuntimeV2Controller::SelectionGate;
    using StateChanged = std::function<void()>;
    using ExternalStates = std::function<output_owner::States()>;
    // gate：出力の経路（Rust の試聴の排他）。versionBlindGate：VERSION BLIND のあいだのほかの Blind との排他（同じ project・
    // 同じ process の別の Hypha も含む。Rust の kirin_hypha_set_version_blind_capture_exclusion）。externalStates：Reference の
    // 外の状態（live 比較・PRE/POST Blind・Record・形式・書き出し・bypass）。出力を取る入口は表（OutputOwnership.h）で決める。
    // selectionReady：新しい選択を公開した（作業スレッドから呼ぶ。待っている役を次の周期まで待たせない）。
    explicit ReferenceComparisonController (juce::File, SelectionGate gate = {}, SelectionGate versionBlindGate = {},
                                            StateChanged = {}, ExternalStates externalStates = {},
                                            StateChanged selectionReady = {}, bool deferInitialMedia = false);
    ~ReferenceComparisonController();
    void setAnalysisOwner(KirinReferenceAnalysisOwner* owner) { analysis->replace(owner); }
    void configure (RuntimeIdentity, double, int);
    void setPresented (bool active) noexcept;
    // Only the editor reports its lifetime; worker/preload observation does not.
    void setEditorPresented (bool active, const void* editor = nullptr, bool hasHostSurface = false) noexcept;
    void setMetricOwnershipLease (std::shared_ptr<void> lease)
    { check.setMetricOwnershipLease (lease); reference.setMetricOwnershipLease (std::move (lease)); }
    void setMetricObservationEnabled (bool enabled) noexcept
    { metricObservationRequested.store (enabled, std::memory_order_release);
      if (!enabled) { check.setMetricObservationEnabled (false); reference.setMetricObservationEnabled (false); } }
    Snapshot snapshot();
    ReferenceComparisonSettings savedSettings();
    TargetService& targetService() noexcept { return targets; }
    bool chooseTarget (const juce::String&, std::uint64_t restoreEpoch = 0);
    bool removeTarget (const juce::String&, std::uint64_t restoreEpoch);
    bool makeTarget (std::uint64_t restoreEpoch = 0);
   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    void setBeforeMakePublishForTest (std::function<void()> probe) { beforeMakePublish = std::move (probe); }
    void setBeforeBlindOutputForTest (std::function<void()> probe) { beforeBlindOutput = std::move (probe); }
    void setBlindReceiptClockForTest (std::uint32_t ms) noexcept { blindReceiptTestMs.store (ms, std::memory_order_relaxed); }
    void setAtBlindCommitForTest (std::function<void(bool)> probe) { atBlindCommit = std::move (probe); }
    void setAfterCrossRoleReceiptReadForTest (std::function<void()> probe) { afterCrossRoleReceiptRead = std::move (probe); }
    void setAfterBlindPressTimeForTest (std::function<void()> probe) { afterBlindPressTime = std::move (probe); }
    void setAfterInheritedWaitReadForTest (std::function<void()> probe) { afterInheritedWaitRead = std::move (probe); }
    void setAfterPlayingArrivalForTest (std::function<void()> probe) { afterPlayingArrival = std::move (probe); }
    void setBeforeInheritedCancelForTest (std::function<void()> probe) { beforeInheritedCancel = std::move (probe); }
    void setBeforeInheritedLapseForTest (std::function<void()> probe) { beforeInheritedLapse = std::move (probe); }
    void setBeforeCheckCommitForTest (std::function<void()> probe) { beforeCheckCommit = std::move (probe); }
   #endif
    void restoreSettings (const ReferenceComparisonSettings&);
    bool selectVersion (const juce::String&, bool automatic = false); // automatic：V の自動特定の AUTO（V の選択だけを替える）
    bool selectPreset (const juce::String&);
    bool selectCheck (const juce::String&);
    bool selectCandidate (const juce::String&, const juce::String& expectedRevision = {});
    bool selectCue (const juce::String&);
    bool selectVisualSlot (int); // Display only; never changes the audible source or gain.
    // B（slot 3）・C（slot 2）の図の A の線の窓。見せ方だけで、音・MATCH・追従の窓は変えない。
    // 開いたリストの回答は、開いたときの役と世代（AWindowTarget）のままのときだけ受ける。確かめて書くまでを selectionLock の
    // 中で行うので、別のスレッドから来る restoreSettings と交差しても、復元した値を古い回答が上書きしない。
    bool selectAWindow (AWindowTarget, AWindowChoice, int seconds = 10);
    bool resetAWindow (AWindowTarget);
    // B の Balance の重ね比べ（見せ方だけ、project に保存する）。変わったら state が変わったと知らせる。
    bool setOverlay (const BalanceOverlay&);
    bool setCheckSong (bool);  // C の比べる値（CUE／SONG）。保存し、host に知らせる
    bool retryPresetSelection();
    bool retryCandidatePreparation();
    bool requestRecovery();
    bool selectB (double, double) noexcept;
    bool selectC (double, double, const juce::String& expectedPlayback = {}) noexcept;
    bool selectRef (double, double) noexcept;              // B（REF）を鳴らす
    bool startRole (int slot, double, double, const juce::String& expectedPlayback = {}) noexcept;
    bool notReadyToStart (int slot);
    bool startOrWait (int slot, double loudness, double peak, int refusalsBefore);
    // B の曲。B が鳴っていれば鳴らしたまま準備して替える。loudness・peak は押したときの A（読めなければ NaN）。
    bool selectSong (const juce::String& songId, double loudness = std::numeric_limits<double>::quiet_NaN(),
                     double peak = std::numeric_limits<double>::quiet_NaN());
    bool selectSongSet (const juce::String& songSetId);    // B SET（Hypha に届いた順位 1〜3）
    // B・C の流し方（LOOP が既定、FOLLOW A は A の DAW の位置から曲全体）。B と C で 1 つ、plugin の state に保存する。
    // 切り替えも復元も鳴らし始めない。手のずらしは見ている役（2 C・3 B）に足し、曲・役が替わると 0 に戻る。
    // loudness・peak：鳴っている役（selectedSlot）の、新しい流し方の窓（windowBlocksFor）の A。無ければ NaN（合わせられ
    // ない役は A へ戻して、新しい MATCH の押し直しを待つ）。止めている間の戻しも新しい MATCH で鳴らし直す。
    void setFollowA (bool follow, double loudness = std::numeric_limits<double>::quiet_NaN(),
                     double peak = std::numeric_limits<double>::quiet_NaN()) noexcept;
    int windowBlocksFor (int slot, bool follow) const { return slotController (slot).matchWindowBlocksFor (follow); }
    bool followA() const noexcept { return followMode.load (std::memory_order_acquire); }
    bool nudgeFollowOffset (int slot, double seconds) noexcept;
    bool resetFollowOffset (int slot) noexcept;
    int selectedSlot() const noexcept  // 選んで鳴らしている役（1 V、2 C、3 B、無ければ 0）
    { return version.outputSelected() ? 1 : check.outputSelected() ? 2 : reference.outputSelected() ? 3 : 0; }
    // C の MATCH の試みを 1 度だけ見る（窓を開き直しても、同じ試みの合わせ直しを立て直さない）。メッセージスレッド。
    bool takeCheckAttempt (std::uint64_t attempt) noexcept
    { if (attempt == checkAttemptSeen) return false; checkAttemptSeen = attempt; return true; }
    // A press that has to wait outside the Reference first (the end of an A/B): take its number and song when it is
    // made, hand them back before requestAudition(), and take them away after it.
    WaitedPress pressNow (int slot);
    void answerWaitedPress (std::optional<WaitedPress>);
    bool requestAudition (int slot, double, double); // Explicit click; stopped transport queues, playing waits while preparing.
    // Control-thread clock, in monotonic seconds; callers may supply it for deterministic scheduling.
    void servicePendingAudition (double, double, bool callbackLive,
        double nowSeconds = juce::Time::getMillisecondCounterHiRes() * 0.001,
        int askedFor = -1); // the role that waited when A was measured (pendingSlot; -1: whichever waits now)
    bool pendingAuditionNeedsService() const;
    void serviceRefusals(); // also when nothing waits: the slow timer is enough
    int pendingSlot() const; // 押した後に待っている役（無ければ 0）
    // 仕様 A：オフライン書き出し（Audio Thread が知らせる）・live 比較の開始では、停止前の選択へ自動で戻さない。
    void noteOfflineRender() noexcept
    {
        offlineRenderEpoch.fetch_add (1, std::memory_order_acq_rel);
        blindSafetyEpoch.fetch_add (1, std::memory_order_release);
        offlineRenderSeen.store (true, std::memory_order_release);
    }
    void forgetHeldAudition();
    void holdForFormatChange (bool changing) noexcept;
    void cancelVersionMediaReattach (const void* editor = nullptr) noexcept;
    void selectA (bool allowFade = true, bool explicitPress = false) noexcept;
    // PRE/POST Blind・LIVE BLIND の Blind の枠を押さえる（表で調べて、gateLock の中で）。B・C・V の戻す控えを譲らせるのは
    // Rust の許可が通った後（bindLocalBlind）。断られたときに利用者の選択を黙って失わない。
    bool reserveLocalBlind (output_owner::Activity = output_owner::Activity::localBlind);
    void bindLocalBlind(std::uint64_t);
    void releaseLocalBlind(std::uint64_t);
   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    bool startBlind (double, double, std::uint64_t expectedWindowEpoch = 0, std::uint64_t expectedOfflineEpoch = 0,
                     std::pair<int, int>* rejection = nullptr) noexcept;
    bool approveBlindLowerAAndStart (double, double) noexcept;
   #endif
    ReferenceStartIntent::Id requestBlind (ReferenceStartIntent::Press pressed, bool approveLowerA = false, bool callbackFresh = false);
    bool endBlindRequest (ReferenceStartIntent::Id);
    ReferenceStartIntent::View startView() const;
    bool cancelPendingVersion (std::uint64_t intentId, const juce::String& identity, std::uint64_t selectedGeneration = 0);
    bool selectBlindStimulus (int) noexcept;
    bool answerBlind (int) noexcept;
    bool revealBlind() noexcept;
    void endBlind() noexcept;
    void suspendAudition() noexcept;
    void observeTransport (std::int64_t, bool, bool) noexcept;
    // allowed：ライセンスを含めて A を聞く・測る。inputAllowed：バイパス・書き出しでない（無ければ allowed）。
    void observeAInput (const juce::AudioBuffer<float>&, std::int64_t, bool, bool, bool, int clock = 0,
                        std::optional<bool> inputAllowed = {}, AInputClockSignature = {}) noexcept;
    void enableVersionTrace() noexcept { version.enableCaptureTrace(); }
    chain_trace::VersionTraceRow versionTraceRow() const noexcept
    { return version.captureTraceRow (versionChosen.load (std::memory_order_relaxed)); }
    bool hasW5Output() const noexcept {
        return auditionHeld() || version.hasOutputPath() || check.hasOutputPath()
            || reference.hasOutputPath() || heldA.held() || heldA.returning();
    }
    bool renderSelectedB (juce::AudioBuffer<float>&, std::int64_t, bool, bool, bool, BeforeAudioWrite = {}, bool* attenuationApplied = nullptr) noexcept;
    // 直前の block で実際に出力を持った役（1 V、2 C、3 B、無ければ 0）。選択ではなく鳴った事実（2026-10-18）。
    int outputSlot() const noexcept { return renderedSlot.load (std::memory_order_relaxed); }
    void noteBypassedBlock() noexcept { renderedSlot.store (0, std::memory_order_relaxed); }
    // A 側の窓の長さ（10 Hz のブロック数）。追従する役は 10 秒、C（固定）は Cue と同じ長さ。図の窓の選択では変わらない。
    int liveWindowBlocks (int slot) const;
    int pendingLiveWindowBlocks() const;
    // 利用者が B／C を選んだまま（停止のあいだも）。戻す保留を立てるために timer を回し続ける。
    bool auditionHeld() const noexcept { return normalOutputSlot.load (std::memory_order_acquire) != 0; }
    bool pendingAuditionNeedsLevel() const; // 新しい MATCH をする保留だけが A の音量を要る（戻すときは要らない）
    // 聴いている役が追従するなら、1 秒ごとに A の直近の履歴で gain を求め直す（メッセージスレッド）。
    bool trackingNeedsService() const noexcept;
    TrackingAction followAudition (const std::vector<KirinMeterHistoryEntry>&, double aSessionPeakDbtp);
    RematchResult rematch (int slot, double aLoudness, double aSessionPeakDbtp); // C の MATCH をもう一度
    VersionIdentity identifyVersions(); // A の直近の指紋で V を特定する（メッセージスレッド）
    // 2026-10-03（R-12）：上限を超えた MATCH の役を、承認した量だけ A を下げて合わせる。下げ終わってから鳴らす。
    LowerAApproval approveLowerAAndPlay (const LowerAOffer&);
    // 承認の申し出を窓に出した（一度だけ）。窓を開き直しても出し直さないために持つ。
    // RETURN：役を止めてから A を通常の音量へ（0.5 秒で上げる）。下げた量で合わせた保留も戻さない。
    void returnAToNormalLevel();
    double heldAttenuationDb() const noexcept { return heldA.targetDb(); }
    // 出力の持ち主の表のための、Reference の中の状態（Blind の枠・VERSION BLIND・下げた A・鳴っている役・控えと待ち）。
    output_owner::States ownOutputStates() const;
    output_owner::States ownOutputStatesRealtime ([[maybe_unused]] bool appCallback = false) const noexcept;
   #if defined (KIRIN_HYPHA_APP_REF_TRIAL)
   #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
    void appTrialHoldA() noexcept { heldA.hold (-6.0); }
    void appTrialScheduleReturnInterleave() noexcept { appTrialReturnInterleave = &heldA; }
   #endif
    template <typename F> void withAppTrialGateLock (F&& f)
    { const juce::ScopedLock lock (gateLock); f(); }
   #endif
    // 表の答え（Reference の中と外の状態で）。入口は押さえる直前に、もう一度これで確かめる。
    output_owner::Decision outputDecision (output_owner::Activity) const;
    // A を観測スレッドへ渡しているか（見せていて Blind の外）。VERSION BLIND の終了の後に戻ることを試験が確かめる。
    bool aInputFeeding() const noexcept { return aFeed.load(); }

private:
    bool admit (int, bool);
    bool requestAuditionOnce (int, double, double);
    void restartWithNewMatch (int slot);  // 選んでいた役を新しい MATCH の押し直しの待ちにする（selectionLock の外）
    // 曲の外で押して覚えた役の、押した時の A（決めるのは押した時、の決まり）。その役の替えの世代と一緒に持つ（selectionLock）。
    struct PressLevel { int slot = 0; std::uint64_t generation = 0; double loudness = 0.0, peak = 0.0; bool ifOutside = false; } rememberedPress;
    std::atomic<bool> followMode { false };
    std::atomic<int> followRole { 0 };  // 最後に押した役（替われば離れた役のずらしを 0 に戻す）
    output_owner::States ownStatesLocked() const;  // gateLock を持って呼ぶ（atomic と gateLock の値だけを読む）
    output_owner::States external() const { return externalStates ? externalStates() : 0; }  // gateLock の外で呼ぶ
    // VERSION BLIND の持ち物。始まりで A を観測へ渡すのを止め、ほかの Blind を締め出す（Blind の枠と barrier）。終わりは
    // どの道でも finishVersionBlindSession だけを通る。A はすぐ観測へ戻し、締め出しは V が出力を返し終えたとき（admit）に、
    // 返すものが無ければすぐ放す。中の Blind が END 以外で終わったとき（取り消し・DAW の状態の読み込み・作り直し・失効）は
    // reconcileVersionBlindSession が定期の処理で拾う。
    enum class BlindStartResult { started, waitForPages, waitStopped, waitPosition, waitOutside, staleRequest, unsafe, busy, notReady, deniedOutput, runtimeRejected };
    struct BlindStartOutcome
    {
        BlindStartResult result;
        // This is the real renderer sequence and token, never the request ID.
        ReferenceSessionIdentity session {};
        RuntimeV2Controller::BlindRejectStage runtimeStage = RuntimeV2Controller::BlindRejectStage::none;
    };
    BlindStartOutcome tryStartBlind (double, double, std::uint64_t expectedWindowEpoch,
                                     std::uint64_t expectedOfflineEpoch, ReferenceBlindApproval approval = {}, bool transfer = false) noexcept;
    bool beginBlindGuard();
    void finishVersionBlindSession (bool failedStartWithNormalV = false);
    void reconcileVersionBlindSession();
    void releaseVersionBlindGuard();
    void refreshObservation();
    RuntimeV2Controller& viewed() noexcept;
    void showNewTargets (const juce::StringArray&, const TargetSnapshot&);
    bool aWindowTargetCurrent (AWindowTarget) const;  // selectionLock を持って呼ぶ
    void advanceAWindowEpoch();                       // gateLock の外で呼ぶ
    bool trialActive() const;
    void clearPendingAudition();
    void appendPendingAudition (Snapshot&, const VisualBinding&, const VisualBinding&) const;
    SelectionGate gate, versionBlindGate;
    ExternalStates externalStates;
    // Gate changes remain serialized; the APP audio reader observes atomic facts.
    std::atomic<bool> blindGuardOwned { false }, localBlindOwned { false };
    std::atomic<bool> aInputPaused { false };  // gateLock：VERSION BLIND を始めてから終わるまで、A を観測スレッドへ渡さない
    std::atomic<bool> blindSessionOpen { false };  // aInputPaused か blindGuardOwned が残っている（定期の処理で片付ける）
    std::uint64_t localBlindEpoch=0;
    std::atomic<bool> presented{false};
    juce::CriticalSection gateLock;
    bool closing = false;
    std::atomic<int> gateOwners { 0 }; // Bit mask retains one external admission across overlapping tails.
    mutable juce::CriticalSection selectionLock;
    juce::CriticalSection targetChoiceLock; // Non-RT: restore and B/target selection commit as whole transactions.
   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    std::function<void()> beforeMakePublish;
    std::function<void()> beforeCheckCommit;
    std::function<void(bool)> atBlindCommit;
    std::function<void()> beforeBlindOutput;
    std::function<void()> afterBlindPressTime, afterCrossRoleReceiptRead;
    std::function<void()> afterPlayingArrival, afterInheritedWaitRead;
    std::function<void()> beforeInheritedCancel, beforeInheritedLapse;
   #endif
    juce::String versionId, receiverId;
    StateChanged stateChanged;
    struct PendingIntent
    {
        PendingAuditionView view;
        juce::String identity;
        std::uint64_t safetyEpoch = 0;
        std::uint64_t intentId = 0;
        std::uint64_t startGeneration = 0;
        RuntimeV2Controller::VersionBankBinding pressBank;
        std::uint64_t pressSelection = 0, pressTicket = 0, pressAuditionEpoch = 0;
        double pageWaitSince = -1.0; // Control-thread monotonic time; slow I/O never cancels the choice.
        bool sawPlayback = false;
        bool resume = false; // 利用者の選択を同じ音・同じ gain で戻す（新しい MATCH はしない）
        bool switching = false; // 鳴っていた役の選択の替え（停止をまたいで待ち、失敗したら選択を手放す）
        double pressLoudness = std::numeric_limits<double>::quiet_NaN(), pressPeak = std::numeric_limits<double>::quiet_NaN();
    } pendingAudition; // selectionLock; control thread only.
    // A came down for a song that has not sounded yet: refused before it does, A goes back up. selectionLock.
    // `heard`: the blocks the role had sounded when the approved audition began. Until then none of them belongs to it.
    struct Lowered { int slot = 0; std::uint64_t choice = 0, heard = 0; double before = 0.0; bool begun = false; };
    std::optional<Lowered> loweredUnheard;
    std::optional<Lowered> unheardLowering (int slot) const;
    bool approvedStartBegins (int slot);
    std::uint64_t approvedHeard = 0; // at the last such beginning; targetChoiceLock
    bool lookRefuses (int slot, const Snapshot& look);
    void undoLowering (const Lowered&);
    PendingAuditionView refusedAside; // selectionLock. The answer to a press that ended nothing of another role
    bool bindReplacementPress (PendingIntent&); // selectionLock
    bool resumeWanted() const;
    bool armResume();
    void dropResume();
    // 鳴っていた（戻る保留・押した後の待ちを含む）役の選択を替えた。新しい選択が公開されたら新しい MATCH で
    // その役のまま鳴らす（押せば即切替）。ほかの役は止めない。continues が false（新しい選択が Kirin OS の
    // 準備待ちで、まだ世代が進んでいない）なら、その役の保留と待ちを手放すだけ。
    // heard は、替える前に heardBeforeChange で見ておく（替えた直後に前の曲が断られて A へ戻っても、選んだ曲は待つ）。
    void continueAfterSwitch (int slot, bool heard, bool continues = true);
    bool heardBeforeChange (int slot);
    void settleSwitchBack();
    std::uint64_t checkAttemptSeen = 0;
    // 鳴っている役の印（normalOutputSlot）を役の実際（出力・戻す控え・選択の替え・待ち）に合わせる。控えが消えて出力も
    // 終わった役の印を残すと、選択を替えただけで鳴り出し、timer が回り続け、V の AUTO が止まる。ライブラリが公開を
    // 引っ込めて控えが消えたときは、その役を「音源が変わった」で止めたと言う。
    void reconcileOutputMark();
    bool waitWhilePreparing (int slot, double loudness, double peak, bool forNextSong = false);
    bool queueAudition (int slot, std::uint64_t safetyEpoch, double loudness = std::numeric_limits<double>::quiet_NaN(),
                        double peak = std::numeric_limits<double>::quiet_NaN(),
                        const RuntimeV2Controller::VersionBankBinding* pressedBank = nullptr, std::uint64_t selection = 0,
                        const juce::String& expectedPlayback = {});
    bool selectCheckRole (const std::function<bool()>& apply);
    bool preparingCheck() const { return switchSlot.load() == 2 && normalOutputSlot.load() == 2; }
    bool preparingReference() const { return switchSlot.load() == 3 && normalOutputSlot.load() == 3; }
    bool preparingVersion() const { return switchSlot.load() == 1 && normalOutputSlot.load() == 1 && version.outputSelected(); }
    RuntimeV2Controller& slotController (int slot) noexcept { return slot == 1 ? version : slot == 3 ? reference : check; }
    const RuntimeV2Controller& slotController (int slot) const noexcept { return slot == 1 ? version : slot == 3 ? reference : check; }
    void ensureReferenceSong (const Snapshot& reference);
    void requestSongPreload (const Snapshot& reference);  // B の一覧を見ているあいだ、押す前に確かめる曲を渡す
    std::shared_ptr<metrics::SeriesCache> metricSeriesCache; // One aggregate B/C cache, not one per role.
    std::atomic<bool> metricObservationRequested {false};
    juce::String metricPriorityKey; // selectionLock
    std::uint64_t metricPriorityGeneration = 1; // selectionLock
    juce::String songSetId, songId; // selectionLock
    std::vector<juce::String> songPreloadOrder; // selectionLock
    std::atomic<int> switchSlot { 0 };        // 選択を替えた役（1〜3）。公開されたら新しい MATCH で鳴らす
    std::array<std::uint64_t, 4> refusalsMet {}; // targetChoiceLock: per role, for a press that waits elsewhere
    std::optional<WaitedPress> waitedPress;    // targetChoiceLock: the next requestAudition answers this one
    std::uint64_t switchGeneration = 0;        // selectionLock：その役の替えた後の選択の世代
    // Even: hidden. Odd: visible, with a new generation on every reopen.
    std::atomic<std::uint64_t> referenceEditorGeneration { 0 };
    std::atomic<bool> offlineRenderSeen { false };
    std::atomic<std::uint64_t> offlineRenderEpoch { 1 };
    ReferenceStartIntent startOwner; // selectionLock; a single reservation for normal and Blind.
    const void* presentingEditor = nullptr; // targetChoiceLock
    juce::String blindSource;  // pinned identity of the selected V (targetChoiceLock)
    ReferenceBlindApproval startApproval;
    std::atomic<std::uint64_t> playingCallbackSerial { 0 };
    std::uint64_t blindPressCallbackSerial = 0; // targetChoiceLock; fixed for the numbered request.
    // Message thread publishes a request id; the audio thread alone publishes its first receipt.
    std::atomic<std::uint64_t> crossRoleRequest { 0 }, crossRoleArrivalId { 0 };
    static constexpr std::uint32_t blindHeartbeatWindowMs = 400;
    std::atomic<std::uint32_t> crossRoleArrivalMs { 0 }, crossRoleArrivalGapMs { 0 };
    std::uint32_t lastPlayingCallbackMs = 0; // Audio thread only.
    // The audio thread alone starts a new run at every playing block that follows a heartbeat
    // window with none, whether or not a request is waiting, and stamps each receipt with its run.
    std::atomic<std::uint64_t> playingRunGeneration { 0 }, crossRoleArrivalRun { 0 };
    std::uint64_t blindCrossRolePressedRun = 0; // targetChoiceLock; the run the press was made in.
    bool lastCallbackPlayedVersion = false, resumedUnderVersion = false; // Audio thread only.
    std::atomic<std::uint64_t> lastInheritedGapSerial { 0 };
    // Zero, a waiting ID, or the same ID with its lapse bit set. Only non-RT retires it.
    static constexpr auto lapseBit = ReferenceStartIntent::maxId + 1;
    static_assert (std::atomic<std::uint64_t>::is_always_lock_free);
    std::atomic<std::uint64_t> inheritedVersionState { 0 };
    void withdrawInheritedVersion (ReferenceStartIntent::Id, bool explicitEnd = false);
    std::uint32_t blindCrossRolePressedMs = 0;
    std::uint32_t blindReceiptClock() const noexcept
    {
       #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        if (const auto ms = blindReceiptTestMs.load (std::memory_order_relaxed)) return ms;
       #endif
        return juce::Time::getMillisecondCounter();
    }
   #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    std::atomic<std::uint32_t> blindReceiptTestMs { 0 };
   #endif
    int blindCrossRoleSlot = 0; // targetChoiceLock
    ReferenceStartIntent::Id expiredCrossRoleBlindId = 0; // selectionLock
    int expiredCrossRoleSlot = 0; // selectionLock
    double expiredCrossRoleWatchAtMs = -1.0; // selectionLock; non-RT monotonic time.
    void copyExpiredCrossRole (Snapshot& result) const noexcept // caller holds selectionLock
    {
        result.expiredCrossRoleBlindId = expiredCrossRoleBlindId;
        result.expiredCrossRoleSlot = expiredCrossRoleSlot;
        result.expiredCrossRoleWatchAtMs = expiredCrossRoleWatchAtMs;
    }
    std::uint64_t blindCrossRoleSafetyEpoch = 0;
    bool liveBlindTransfer = false, blindCrossRoleUnconfirmed = false;
    std::atomic<std::uint64_t> blindSafetyEpoch { 1 };
    ReferenceStartIntent::Identity startIdentity (int slot) const;
    bool serviceBlindIntent (double, double, bool);
    void invalidateBlindWait();
    bool recordAuditionIntent (PendingIntent&);
    bool waitedPressStands (int slot);
    void endRefusedWaits (int slot, std::uint64_t choice);
    void endAnsweredRefusal();
    void answerPress (int slot, const juce::String& reason, bool endedWait = false, bool blind = false);
    void sayWhy (int slot, const juce::String& reason, bool endedWait, bool blind, const PendingAuditionView& before);
    PendingAuditionView snapshotAnswer() const;
    void forgetAnswers (int slot);
    void refusePress (int slot, const juce::String& reason, bool endedWait = false, bool blind = false);
    bool refusedInStart (int slot, int refusalsBefore);

    std::atomic<std::uint64_t> activePendingIntent { 0 };
    std::atomic<std::uint64_t> pendingSafetyEpoch { 0 };
    std::atomic<int> pendingInputSafety { -1 }; // -1: no callback yet, 0: forbidden, 1: allowed.
    std::optional<ReferenceComparisonSettings> pendingSettings;
    bool configured = false;
    std::atomic<int> viewedSlot { 2 }, normalOutputSlot { 0 };
    std::uint64_t restoreEpoch = 1; // selectionLock; restore invalidates even unchanged source.
    std::uint64_t aWindowEpoch = 1;  // selectionLock：役の切替・復元・形式の変更・Blind の開始で進める（AWindowTarget）
    std::atomic<int> renderedSlot { 0 };  // Audio Thread が store だけする（outputSlot）
    std::atomic<bool> versionChosen { false };
    bool versionAuto = false; // selectionLock：V の Version は AUTO が選んだ（利用者が選ぶと false）
    std::atomic<std::uint64_t> inputFormat { 1 }; // counts configure()
    std::uint64_t rtInputFormat = 0;              // Audio thread only, with the three below
    bool rtPlaying = false, rtInputAllowed = false, rtInputObserved = false;
    void meetInputFormatRealtime() noexcept;
    juce::AudioBuffer<float> bScratch { 2, referenceBlockFrames }, cScratch { 2, referenceBlockFrames }, rScratch { 2, referenceBlockFrames };
    juce::AudioBuffer<float> handoffBlend { 2, referenceBlockFrames };
   #if defined (KIRIN_HYPHA_APP_REF_TRIAL) && defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
    mutable HeldAttenuation* appTrialReturnInterleave = nullptr; // one audio-thread test injection
   #endif
    HeldAttenuation heldA;  // 承認して A（POST の出力全体）を下げている量。RETURN まで保つ
    std::shared_ptr<ReferenceAnalysis> analysis=std::make_shared<ReferenceAnalysis>();
    std::shared_ptr<VisualPreferences> visualPreferences = std::make_shared<VisualPreferences>();  // 観測スレッドが読むので visual より先に作る
    RuntimeV2Controller version, check, reference;
    TargetService targets;
    VisualObservation visual;
    // A を観測スレッドへ渡す（Audio Thread）。aFeed：見せていて Blind の外のときだけ渡す。aWriters：片付けで、Audio Thread が
    // 渡し終えるのを待つ（2026-10-04、A の取り込みの部品をやめたときにそこから移した守り）。
    AInputRelay aInput;
    std::atomic<bool> aFeed { false };
    std::atomic<int> aWriters { 0 };
    BlindSlot blindSlot;  // VERSION BLIND とローカル Blind は 1 つだけ
};
}
