#pragma once
#include <map>
#include <set>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "HyphaReferenceAction.h"
#include "HyphaReferenceRoleState.h"
#include "HyphaReferenceCheckChange.h"
#include "HyphaReferenceAWindowControl.h"
#include "HyphaReferenceTargetBar.h"
#include "HyphaReferenceGainText.h"
#include "HyphaOsAccess.h"
#include "HyphaPresentationContext.h"
#include "HyphaReferenceGuide.h"
#include "HyphaReferenceStatusModel.h"
#include "HyphaReferenceSelectorLookAndFeel.h"
#include "HyphaReferenceSelectionControl.h"
#include "HyphaReferenceHelp.h"
#include "HyphaReferenceStatusStrip.h"
#include "HyphaReferenceComparisonView.h"
#include "HyphaReferenceSongList.h"
#include "HyphaReferenceCheckTabs.h"
#include "HyphaReferenceSongSwitch.h"
#include "HyphaReferenceChangeNotes.h"
#include "reference_audition/ReferenceCuePart.h"
#include "reference_audition/ReferenceKirinSpectrum.h"
#include "reference_audition/ReferenceRuntimeV2Measurement.h"
#include "reference_audition/ReferenceRuntimeV2Profile.h"
#include "reference_audition/ReferencePendingAudition.h"
#include "reference_audition/ReferenceTrackingState.h"

namespace hypha::reference_ui
{
struct SelectionOption
{
    juce::String id;
    juce::String label;
    juce::String checkLabel {}, itemLabel {}; // a CHECK target's two parts, when the runtime gives them
    juce::String workId {}, versionId {};     // a Version's song and its version in Kirin OS
    bool elsewhere = false;                   // a Version of another song (HyphaReferenceVersionRows.h)
    int sourceIndex = 0; juce::String sourceIdentityKey {}; // source order and identity across Checks
    juce::String revisionId {}; // offered candidate revision, not presentation text
};

// B の曲の Kirin OS の値（既定の Cue）。B の一覧と Balance に出す。
struct SongFact
{
    double lufsI = std::numeric_limits<double>::quiet_NaN();
    double loudnessOffsetLu = 0.0;  // 鳴らす音が lufsI より大きく測れる量（mono の曲を stereo の track で +3.01 LU）
    bool prepared = false;
    bool loaded = false;  // Hypha が確かめ終えている（押せばすぐ替わる）
    reference_audition::RuntimeSongPreparation preparation; // Kirin OS がこの曲を準備している状態
    std::vector<double> centersHz;
    std::vector<float> medianDb;
    reference_audition::CuePart part = reference_audition::CuePart::unknown; // 既定Cueの部位（凡例「Bサビ 1:02-1:24」）。Cue未指定ならKirin OSのサビ候補。
    double partStartSeconds = std::numeric_limits<double>::quiet_NaN(), partEndSeconds = std::numeric_limits<double>::quiet_NaN();
    bool sourceMissing = false; // published B set reports a missing source, independently of its title
    std::int64_t sampleRateHz = 0;
};
// C の Cue の値がまだ無いとき：曲全体の値で比べている（wholeSong）／曲全体のスペクトルの定義が A と違うので出さない
// （noSpectrum。ReferenceWholeSongSpectrum.h）。
enum class CueSubstitute { none, wholeSong, noSpectrum, cueRateMismatch, lengthDiffers };
struct State
{
    std::shared_ptr<const reference_audition::ChangeNotes> changeNotes;
    bool targetsEnabled = false, targetSelected = false, checkDetailsOpen = false;
    int checkChartIndex = 0; // local visual selection; no audition or persisted state
    reference_audition::TargetSnapshot targets;
    bool osOnline = false, libraryReceived = false, blindLargeScreen = true;
    bool separateComparisons = false, versionReady = false, checkReady = false;
    PlaybackWait playbackWait = PlaybackWait::unknown;
    SourceStep versionStep = SourceStep::waitingForKirinOs, checkStep = SourceStep::waitingForKirinOs;
    // 断られた役の理由のコード（案内に残す。2026-10-18）。断られていなければ空。
    juce::String versionRejectionCode, checkRejectionCode, referenceRejectionCode;
    int comparisonSlot = 2, audibleComparisonSlot = 0;
    bool transportPlaying = false, versionArmable = false, checkArmable = false, versionBlindArmed = false;
    int switchingSlot = 0;  // 新しい選択が鳴るのを待っている役（ボタンは待ちの色、A は点けない）
    bool matchProvisional = false;  // C は今ある A で合わせて鳴っている（窓がたまったら合わせ直す）
    reference_audition::PendingAuditionView pendingAudition;
    juce::String versionId;
    std::vector<SelectionOption> versions;
    juce::String versionPlaying, versionPositioning;  // V keeps one Version while the next is positioned (names; else empty)
    Readiness readiness = Readiness::disconnected;
    juce::String title;
    juce::String sourceLabel, meterReferenceSong;
    juce::String status;
    bool kirinOsRequest = false;  // status は Kirin OS へ頼んだことの途中の文（段階の文より先に言う。HyphaReferenceRuntimeStatus.h）
    juce::String alignmentLabel;
    double aIntegratedLoudness = unavailableValue();
    double aMaximumTruePeakDbtp = unavailableValue();
    double adjustedBIntegratedLoudness = unavailableValue();
    double adjustedBMaximumTruePeakDbtp = unavailableValue();
    double appliedGainDb = unavailableValue();  // 下げる前の A の基準（グラフをそろえる）。読みは displayGainDb を通す
    double heldAttenuationDb = 0.0;              // 承認して A を下げている量（0 以下。2026-10-03、R-12）
    bool aAvailable = false, checkGuideRequested = false, appComparisonOwnsGuide = false; // C のページか押下を利用者が選んだ
    bool gainLimited = false, appEndReturnedToA = false; // REFERENCE guide heading only
    AppPickerGuideLine appPickerGuideLine = AppPickerGuideLine::ordinary;
    bool comparisonFallbackOriginal = false;
    bool originalAudition = false; // Explicit OS mode, not a failed match.
    bool bSelected = false;
    bool auditionBuffered = false;
    bool audibleHeard = false;  // 選んで鳴らしている役の音が本当に出ている（読み込み中・ページの不足は false で A が鳴る）
    os_access::State osAccess = os_access::State::unowned;
    BlindPhase blindPhase = BlindPhase::unavailable;
    int activeBlindStimulus = 0;
    int pendingBlindStimulus = 0, answeredBlindStimulus = 0;
    bool blindStimulusOneHeard = false, blindStimulusTwoHeard = false;
    bool blindPaused = false, blindOutsideSong = false, versionMediaWaiting = false;
    bool blindLowerAApprovalRequired = false;
    double blindRequiredAAttenuationDb = 0.0;
    juce::String blindReveal;
    bool blindOneIsComparison = false;  // 開示の後：1 が比べる側（VERSION BLIND の画面の「1: V」）
    juce::String presetId;
    juce::String checkId;
    juce::String candidateId;
    juce::String cueId;
    juce::String presetName;
    juce::String checkLabel;
    juce::String candidateName;
    juce::String cueLabel;
    juce::String comparisonMode;
    juce::String presentationLayout { "auto" };
    std::vector<juce::String> viewBindings;
    std::vector<SelectionOption> presets;
    std::vector<SelectionOption> checks;
    std::vector<SelectionOption> candidates;
    std::vector<SelectionOption> cues;
    std::shared_ptr<const reference_audition::RuntimeDetailedMeasurement> detailedMeasurement;
    // 範囲の帯（HyphaReferenceRangeStrips.h）：C の曲の Kirin OS の詳しい値（Cue で切り出す）。
    std::shared_ptr<const reference_audition::RuntimeDetailedMeasurement> cueMeasurement;
    std::shared_ptr<const reference_audition::VisualTimeline> visualTimeline;
    double visualPositionSeconds = -1.0;
    std::shared_ptr<reference_audition::VisualPreferences> visualPreferences;
    reference_audition::AWindowChoices aWindows; // B・C の図の A の線の窓
    reference_audition::AWindowTarget aWindowTarget; // リストの回答を結ぶ役と世代
    reference_audition::BalanceOverlay overlay;      // B の Balance の ONE／ALL と出した線（見せ方だけ）
    juce::String overlayPointed;                     // ALL で一覧の指している行（その線を強める）
    std::vector<std::shared_ptr<const reference_audition::RuntimeProfile>> profiles;
    juce::Point<float> chartPointer { -1.0f, -1.0f };  // where the pointer reads a spectrum chart
    std::vector<float> liveSpectrumDbfs;
    float liveSpectrumMinimumHz = 0.0f, liveSpectrumMaximumHz = 0.0f;
    std::int64_t sourceSampleRateHz = 0;
    std::int64_t hostSampleRateHz = 0;
    bool candidatePreparationPending = false;
    juce::String actionText;   // ボタンの文。action と一緒に決める
    ActionIntent action;       // 押したときにすること（ほかの印から推し量らない）
    // B（REF）。Hypha に届いた B セット（B SET）と、選んでいるセットの曲。
    bool referenceReady = false, referenceArmable = false;
    reference_audition::TrackingState tracking = reference_audition::TrackingState::none; // 聴いている役の合わせ方
    SourceStep referenceStep = SourceStep::waitingForKirinOs;
    std::vector<SelectionOption> songSets, songs;
    std::vector<SongFact> songFacts; // songs と同じ順
    std::map<juce::String, std::vector<juce::String>> checkViewBindings; // V のタブの Check ごとの表示
    juce::String songSetId, songId, songSetsIssue; // songSetsIssue：Kirin OS のセットを読めなかった理由（空なら無し）
    juce::String audibleSongId, songInOtherSet;  // 実際に出力へ出ている曲（選んだ曲とは別）／選んだ曲が別のセットの物の時の名
    // 同じ定義・同じ区間・同じ音量で比べる値。A の直近の窓（Kirin OS の Cue と同じ定義）と C の Cue の
    // 値（gain の前）、gain をそろえる基準（A の窓の音量・Cue の Integrated）、C の画面の Cue の時間軸。
    std::shared_ptr<const reference_audition::KirinSpectrumWindow> aKirin, cueKirin;
    reference_audition::CuePart cuePart = reference_audition::CuePart::unknown;  // C の Cue が曲のどの部分か（凡例）
    std::set<juce::String> listeningChecks;  // 耳で聴き比べる Check（図の代わりに聴き比べの案内を出す）
    double peakShortfallDb = 0.0;  // 鳴っている役が上限まで上げても A に届かない量（0 なら上限による不足なし）
    double rangeShortfallDb = 0.0; // MATCH の幅で残る差（正：A より小さい、負：大きい）
    double aWindowLoudness = std::numeric_limits<double>::quiet_NaN(), cueLoudness = std::numeric_limits<double>::quiet_NaN();
    double cueLoudnessOffsetLu = 0.0;  // C の鳴らす音が cueLoudness より大きく測れる量（mono を stereo の track で +3.01 LU）
    int aWindowBlocks = 0, aWindowNeededBlocks = 0; // 仕様 C：A の窓に入った点と、C の MATCH に要る点（10 Hz）
    double cueStartSeconds = std::numeric_limits<double>::quiet_NaN(), cueEndSeconds = std::numeric_limits<double>::quiet_NaN();
    double sourceDurationSeconds = std::numeric_limits<double>::quiet_NaN(), cuePlayheadSeconds = std::numeric_limits<double>::quiet_NaN();
    bool cueLoops = false;      // C の Cue が終わりで頭へ戻る（Kirin OS の印か、A の位置を追わない Cue）
    bool referenceWraps = false;  // B の Cue が同じく繰り返す
    bool followA = false; double followOffsetSeconds = 0.0, audibleFollowOffsetSeconds = 0.0;  // FOLLOW A と、見ている・鳴っている役のずらし（秒）
    double wholeSongLoudness = unavailableValue();  // 見ている役（B・C）の曲全体の LUFS-I（FOLLOW A の MATCH の基）
    int publicationReturn = 0;    // 見ている役を Kirin OS の公開が変えた（1）・外した（2）ので A へ戻した
    juce::String publicationIssue;  // B の画面で言う：新しい公開を読めなかった・曲を外した（文）
    juce::String preparationOverdue; // 待ちが上限を超えたときの「理由 / 直し方」（HyphaReferencePreparationWatch）
    reference_audition::RuntimeSongPreparation rolePreparation; // 見ている役の曲を Kirin OS が準備している状態
    CueSubstitute cueSubstitute = CueSubstitute::none;          // C の Cue の値が無いときの代わり（状態の行が言う）
    SongComparison song;  // C の CUE／SONG。SONG で比べる間は aKirin・cueKirin が A FROM START と C の曲全体（applySongComparison）
};

// 画面が読む gain：比べる側に掛かる gain（下げる前の A の基準）に、承認して下げた A の量を足す。読みはすべてここを
// 通し、部品は自分で足さない（足す所と足さない所があると、同じ大きさの曲が +0.0 と +6.0 に分かれた。2026-10-06）。
// 数の書き方は gainText（HyphaReferenceGainText.h）。
inline double displayGainDb (const State& state, double gainDb) noexcept
{
    return gainDb + state.heldAttenuationDb;
}

// 鳴っていない曲を押したときの gain（下げる前の A の基準）：A の窓 −（その曲の Cue の値 + 鳴らす音が大きく測れる量）。
// 鳴らしたときの MATCH と同じ数（mono の曲を stereo の track で +3.01 LU。INV-S47）。B の一覧と Balance はここを通す。
inline double songMatchGainDb (const State& state, const SongFact& fact) noexcept
{
    return std::isfinite (state.aWindowLoudness) && std::isfinite (fact.lufsI)
        ? state.aWindowLoudness - (fact.lufsI + fact.loudnessOffsetLu) : std::numeric_limits<double>::quiet_NaN();
}

inline bool canSelectB (const State& state) noexcept
{
    return os_access::featureReady (state.osAccess)
        && state.readiness == Readiness::ready && state.auditionBuffered
        && state.aAvailable;
}

inline bool canStartBlind (const State& state) noexcept
{
    return state.blindPhase == BlindPhase::available
        && state.playbackWait != PlaybackWait::postBypassed
        && ! state.blindLowerAApprovalRequired
        && (state.separateComparisons ? state.osAccess != os_access::State::unowned
            && state.libraryReceived && state.aAvailable && state.transportPlaying : canSelectB (state));
}

inline bool canArmVersionBlind (const State& state) noexcept
{
    return state.separateComparisons && state.comparisonSlot == 1
        && state.playbackWait != PlaybackWait::postBypassed
        && state.libraryReceived && state.osAccess != os_access::State::unowned
        && state.versionId.isNotEmpty() && state.versionArmable
        && !state.blindLowerAApprovalRequired && !isBlindSession (state.blindPhase);
}

// B and C as their buttons deliver them: Kirin OS has sent the library, the DAW plays A, and the
// source itself is ready.
inline bool canHearVersion (const State& state) noexcept
{
    const bool sources = state.osAccess != os_access::State::unowned
        && state.libraryReceived && state.aAvailable;
    return state.separateComparisons ? sources && state.versionReady : canSelectB (state);
}

inline bool canHearCheck (const State& state) noexcept
{
    return state.separateComparisons && state.osAccess != os_access::State::unowned
        && state.libraryReceived && state.aAvailable && state.checkReady;
}

inline bool canHearReference (const State& state) noexcept
{
    return state.separateComparisons && state.osAccess != os_access::State::unowned
        && state.libraryReceived && state.aAvailable && state.referenceReady;
}

class Component final : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    Component();
    ~Component() override { setLookAndFeel (nullptr); }

    void setPresentationContext (presentation::Context next)
    {
        if (presentationContext == next) return;
        presentationContext = next;
        selectorLookAndFeel.setPresentationContext (next);
        // 子の部品を巡って渡す（手で並べると MATCH のボタンだけ漏れ、300% でも 100% の字だった。2026-10-06）。
        // 状態の行は足元の段に移ると REF の子ではないので、それも巡る。
        passPresentationContext (*this, next);
        passPresentationContext (statusStrip, next);
        // 大きさで出し分ける操作（300% の C の MATCH・選択欄）も新しい大きさに合わせる（2026-10-18：300% から小さくすると残った）。
        setState (State (current));
    }

    std::function<void()> onSelectA;
    std::function<void()> onSelectB;
    std::function<void(juce::PopupMenu, const juce::PopupMenu::Options&, std::function<void(int)>)> presentCompactChartMenu;
    std::function<void()> onSelectC;
    std::function<void()> onSelectRef;                                    // B（REF）
    std::function<void(const juce::String&)> onSelectSong, onSelectSongSet; // B の曲と B SET
    std::function<void(const juce::String&)> onSelectVersion;
    std::function<void(const juce::String&)> onSelectPreset;
    std::function<void(const juce::String&)> onSelectCheck;
    std::function<void(const juce::String&, const juce::String&)> onSelectCandidate;
    std::function<void(const juce::String&)> onSelectCue;
    std::function<void(int)> onSelectVisualSlot;
    std::function<bool(int)> pageCurrent; // 描いている画面がまだ今の画面か（古い画面のタブの押しは捨てる）
    // A の窓のリストの回答（見せ方だけ）。開いたときの役と世代を一緒に渡す。
    std::function<void(reference_audition::AWindowTarget, reference_audition::AWindowChoice, int)> onSelectAWindow;
    std::function<void(reference_audition::AWindowTarget)> onResetAWindow;
    std::function<void(const reference_audition::BalanceOverlay&)> onOverlayChange; // 重ね比べ（保存して host に知らせる）
    std::function<void()> onMatch;        // 鳴っている C の MATCH をもう一度
    std::function<void(bool)> onSetFollowA, onSetCheckSong; std::function<void(int, double)> onNudgeFollow; std::function<void(int)> onResetFollow;  // B・C の流し方とずらし
    std::function<void()> onAction;
    std::function<void()> onStartBlind;  // 始めた後の 1・2・開示・終了は PRE/POST Blind と同じ画面（HyphaVersionBlindScreen.h）
    std::function<void(const juce::String&)> onExplain; // why a B or C cannot be heard yet, on click
    std::function<void(const reference_audition::TargetRequest&)> onTargetRequest;
    // False while APP covers the whole body: no keys, drops or read-out reach it.
    bool referenceInputPresented() const noexcept { return isVisible() && isEnabled() && ! getLocalBounds().isEmpty(); }
    bool isInterestedInFileDrag (const juce::StringArray&) override
    { return referenceInputPresented() && current.targetsEnabled && current.comparisonSlot == 3 && ! isBlindSession (current.blindPhase); }
    void filesDropped (const juce::StringArray& files, int, int) override
    { dragActive = false; repaint(); if (isInterestedInFileDrag (files) && onTargetRequest) onTargetRequest ({ reference_audition::TargetRequest::Action::importFiles, files, {}, current.targets.restoreEpoch }); }
    void fileDragEnter (const juce::StringArray&, int, int) override { dragActive = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragActive = false; repaint(); }
    // What a button and its key ask for (HyphaReferenceNavigation.cpp). Each answers with why it did
    // nothing (English), or with nothing. slot: 0 A, 1 V, 2 C, 3 B. direction: -1 or +1.
    juce::String requestRole (int slot);
    juce::String requestCheckMatch();
    juce::String requestVersionBlind();
    juce::String stepSong (int direction);
    juce::String stepVersion (int direction);
    juce::String stepTab (int direction);
    juce::String stepCue (int direction);
    juce::String stepSet (int direction);
    void setState (State);
    // 状態の行は、足元の段があるとき（150% 以上）はどの画面でも足元の左に出す（エディターが決めて置く。
    // 2026-10-04）。足元の段が無い 100%・125% は REF の一番下（同じ左下）。
    bool statusInFooter() const noexcept { return statusFooterMode; }
    bool wantsReferenceStatusInPanel() const noexcept; bool footerWouldCutStatus (juce::Rectangle<int> footer) const;
    // 状態の行に押せるボタン（承認・VERSION BLIND）があるか。知らせと重なるときは行を REF の中へ戻す。
    bool statusRowHasControls() const noexcept;
    // Blind の開始・比較中・中断のあいだは状態の行を出さない（Blind の画面が自分の段に出す。状態の文や gain は
    // どちらが鳴っているかの手がかりになる）。REVEAL の後は出す。
    bool statusRowConcealed() const noexcept;
    std::function<double()> checkChangeClock = juce::Time::getMillisecondCounterHiRes; // monotonic milliseconds
    void setStatusInFooter (bool value) { if (statusFooterMode != value) { statusFooterMode = value; resized(); repaint(); } }
    StatusStrip& footerStatusStrip() noexcept { return statusStrip; }
    // 状態の文の出し方（区切りごとに入るところまで）。足元で切れているときに文を指すと、全文を足元の段に出す。
    struct StatusTextLayout
    {
        StatusLine line;
        juce::Rectangle<int> primary, textArea, gainArea;
        juce::String text, gain;  // text：出す文（訳した後、区切りごとに入るところまで）
        bool cut = false;
    };
    juce::StringArray checkNowCandidates() const;
    StatusTextLayout statusTextLayout (juce::Rectangle<int> statusArea) const;
    juce::String statusLineHelp (juce::Point<int> stripPoint) const;
    juce::String statusLineWhole() const;  // 状態の文が切れているときの全文（切れていなければ空）
    const State& state() const noexcept { return current; }
    bool detailedLayout() const noexcept;
    int comparisonButtonWidth() const noexcept { return (presentationContext.referenceCheck || versionSharedRail()) && presentationContext.density == observatory::Density::observatory ? 44 : detailedLayout() ? 80 : current.separateComparisons ? 36 : 48; }
    // Whether the last paint showed the guide whole (HyphaReferenceGuide.h); checked by the tests.
    const GuideFit& guideFit() const noexcept { return lastGuideFit; }
    juce::Rectangle<int> observationWindowBounds() const noexcept;
    juce::Rectangle<int> cueTimelineBounds() const noexcept;
    bool chartFirstB() const noexcept { return presentationContext.logicalWidth >= 450 && current.separateComparisons && current.comparisonSlot == 3 && ! guideShown && ! isBlindSession (current.blindPhase); }
    bool shortPanel() const noexcept { return getHeight()<150 && !isBlindSession(current.blindPhase); }
    bool versionSharedRail() const noexcept { return versionPage() && detailedLayout(); }
    uint8_t watchVersionGroup() const
    {
        if (! versionDetailsOpen || versionTab == "whole") return 6; // WHOLE then its detail.
        if (versionTab == "v-stereo" || versionTab == "v-correlation") return 5;
        if (versionTab == "v-dynamics" || versionTab == "v-movement" || versionTab == "v-attack" || versionTab == "v-onset") return 4;
        return 1; // TONE, including the same native LOW END bands.
    }
    reference_audition::VisualViewChoice watchVersionSelection() const
    {
        const auto range = comparisonView.selectedRange();
        return comparisonView.isVisible() && current.visualTimeline && current.visualTimeline->binding.source
            ? reference_audition::VisualViewChoice { current.visualTimeline->binding.source->sourceFileSha256,
                range.getStart(), range.getEnd(), comparisonView.selectionFollowsPlayback(), false } : reference_audition::VisualViewChoice {};
    }
    bool standardCheckChart() const noexcept { return checkPage() && presentationContext.density == observatory::Density::standard; }  bool singleChartCheck() const noexcept { return presentationContext.referenceCheck && presentationContext.density == observatory::Density::observatory && ! checkPage(); } bool chartMenuEntry() const { return ! listeningCheck() && ((standardCheckChart() && detailsOpen) || (singleChartCheck() && ! isBlindSession (current.blindPhase) && ! current.viewBindings.empty())); } // 200% の C も 150% と同じ「図」の一覧
    bool denseStatusCChart() const noexcept
    {
        return standardCheckChart() && (statusRowHeight() > 24 || (! guideShown && checkFooterHeight() > 0));
    }
    int panelHeaderHeight() const noexcept { return shortPanel() ? 20 : standardCheckChart() ? (denseStatusCChart() ? 24 : 26) : (presentationContext.referenceCheck || versionSharedRail()) && detailedLayout() ? (presentationContext.density == observatory::Density::observatory ? 26 : 28) : detailedLayout() ? 42 : 34; }
    int panelPickerHeight() const noexcept { return shortPanel() ? 18 : 24; }
    int panelGap() const noexcept { return shortPanel() ? 2 : denseStatusCChart() ? 0 : versionSharedRail() ? 3 : 4; }
    juce::Rectangle<int> panelArea() const noexcept { return getLocalBounds().reduced(6,chartFirstB() && presentationContext.logicalWidth < 600 ? 2 : shortPanel() || standardCheckChart() || versionSharedRail() ? 3 : presentationContext.referenceCheck && presentationContext.density == observatory::Density::observatory ? 3 : presentationContext.referenceCheck && presentationContext.density == observatory::Density::inspection ? 5 : 6).withTrimmedBottom (targetBar.isVisible() && ! chartFirstB() ? targetBar.rowHeight() + 3 : 0); }

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void resized() override; void visibilityChanged() override { if (isVisible()) resized(); } // hidden, it is not laid out

    // 300% の B・C・V で指している項目の説明（英語。HyphaReferenceHelp.h・HyphaReferenceHoverHelp.cpp）。エディターの
    // 説明の行（PluginEditorHelpLine.cpp）が足元に出す。`local` は REF の中の位置（試験も使う）。
    juce::String helpAt (juce::Point<int> local);
    bool helpInLine() const noexcept;

private:
    class SideButton final : public juce::TextButton
    {
    public:
        explicit SideButton (const juce::String& text);
        void setPresentationContext (presentation::Context next)
        {
            presentationContext = next;
            getProperties().set ("presentation_width", next.logicalWidth);  // どのボタンも今の文脈か（試験）
        }
        // Not ready yet: drawn like a disabled button, but a click still reaches onClick to explain.
        void setReady (bool next) { if (ready != next) { ready = next; repaint(); } }
        // 予約（DAW の再生を待つ）の印。部品の性質 "waiting" にも置く（試験・読み上げが文字に頼らない）。
        void setAttention (bool next) { if (attention != next) { attention = next; getProperties().set ("waiting", next); repaint(); } }
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;

    private:
        presentation::Context presentationContext = presentation::defaultContext();
        bool ready = true, attention = false;
    };

    static void passPresentationContext (juce::Component& parent, presentation::Context next)
    {
        for (auto* child : parent.getChildren())
        {
            if (auto* button = dynamic_cast<SideButton*> (child)) button->setPresentationContext (next);
            passPresentationContext (*child, next);
        }
    }

    TargetBar targetBar;
    bool dragActive = false, detailsOpen = false, versionDetailsOpen = false;
    State current;
    bool guideShown = false;
    GuideFit lastGuideFit;
    juce::Rectangle<int> observationArea;
    ComparisonView comparisonView;
    ChangeNotesView changeNotesView;
    presentation::Context presentationContext = presentation::defaultContext();
    ReferenceSelectorLookAndFeel selectorLookAndFeel;
    juce::Label connectionStatus;
    SelectionControl presetBox;
    SelectionControl versionBox;
    SelectionControl checkBox;
    SelectionControl candidateBox;
    SelectionControl cueBox;
    std::array<juce::Label, 5> selectionReadouts;
    SideButton aButton { "A" };
    SideButton bButton { "V" };   // V（Version）。ID は既存の契約のため "reference-b" のまま
    SideButton cButton { "C" };
    SideButton refButton { "B" }; // B（REF、B セットの曲）
    SelectionControl songSetBox, songBox;  // bind an open menu to the advertised keys, not mutable indexes
    SongList songList; // B の画面の左の曲の一覧
    OverlaySwitch overlaySwitch; // B の Balance の ONE／ALL（HyphaReferenceRoles.cpp・HyphaReferenceOverlay.h）
    CheckTabs checkTabs; // C の画面の Check のタブ（CHECK セットの順）
    SelectionControl checkSongBox, checkChooser;
    bool compactChartMenuActive = false;
    juce::Component::SafePointer<juce::TextButton> chartOffsetValue;
    std::uint64_t chartMenuEpoch = 0;
    bool compactChartOffset() const;
    static juce::String compactChartName (const juce::String&);
    void openCompactChartMenu();
    SideButton matchButton { "MATCH" }, detailsButton { "DETAILS" };
    SongSwitch songSwitch; // C の比べる値 CUE／SONG（Cue の段の右。HyphaReferenceCheckPage.cpp）
    SideButton blindButton { "VERSION BLIND" };
    std::array<SideButton, 5> playbackButtons { SideButton ("LOOP"), SideButton ("FOLLOW A"), SideButton ("-"), SideButton ("0.00 s"), SideButton ("+") };
    void configurePlayback(); void syncPlayback (bool blindSession); void layoutPlayback (juce::Rectangle<int>); int playbackRowWidth() const;
    SideButton actionButton { "OPEN KIRIN OS" };
    std::array<AWindowControl, 3> aWindowControls; // 図の凡例の A の場所（図ごとに 1 つ）。B の Balance は 1 番目
    juce::Rectangle<int> balanceBounds;            // B の画面の Balance
    StatusStrip statusStrip;  // 状態の行と、VERSION BLIND・アクションのボタン（HyphaReferenceStatusRow.cpp）
    std::vector<help::Region> helpRegions;  // 最後に描いた図に添えた説明の場所
    bool statusFooterMode = false; CheckChangeNotice checkChangeNotice;
    int statusRowHeight() const noexcept;
    bool showCheckPurpose (juce::Rectangle<int>) const noexcept; bool keepPanelStatus (juce::Rectangle<int>) const;
    int observationTopGap (juce::Rectangle<int>) const noexcept; int checkPurposeRowHeight() const noexcept { return presentationContext.logicalWidth >= 1000 ? 28 : 20; }
    bool statusLineShown() const noexcept;
    void layoutStatusRow (juce::Rectangle<int>);
    void configureAWindowControls();
    void layoutAWindowControls();
    void paintStatusRow (juce::Graphics&, juce::Rectangle<int>) const;

    // B（REF）の役のボタンと B SET・曲の選択（HyphaReferenceRoles.cpp）。
    void configureRoles();
    void syncRoles (bool blindSession);
    bool explainReference();
    void applyOverlay (reference_audition::BalanceOverlay);  // 見せ方だけ（編集画面を閉じても残る所へも書く）
    // C の画面（300%）。CHECK SET・Check のタブ・曲・Cue・MATCH、4 帯域と Cue の時間軸
    // （HyphaReferenceCheckPage.cpp）。
    bool checkPage() const noexcept;
    // 2026-10-04：選択欄は A・B・C・V のボタンの段、MATCH はタブの段、CUE は Cue の時間軸の段に置く（図を大きく）。
    static constexpr int checkPageRows = 28; // タブ（右に A の読みと MATCH）。入りきらなければ 2 段（checkTabsHeight）
    static constexpr int checkFooterRow = 24; // 4 帯域の 1 段・CUE と時間軸の 1 段
    bool rolePage() const noexcept;  // 300% の B・C・V（Blind の外）
    int checkFooterHeight() const noexcept;
    int checkFooterHeightFor (juce::Rectangle<int> area) const noexcept;
    void configureCheckPage();
    void chooseTab (const juce::String& checkId);
    void syncCheckPage (bool blindSession);
    int checkTabsHeight() const;  // C は Check のタブが 1 段に入らなければ 2 段ぶん（2026-10-05）
    void layoutCheckPage (juce::Rectangle<int>& area, juce::Rectangle<int> selectors);
    void paintCheckPageLabels (juce::Graphics&) const;
    // 耳で聴き比べる Check（Kirin OS の audition_only）。C の画面は図の代わりに案内を出す。
    bool listeningCheck() const;
    void paintListeningPanel (juce::Graphics&, juce::Rectangle<int>) const;
    juce::Rectangle<int> paintCheckFooter (juce::Graphics&, juce::Rectangle<int> area) const;
    // V の画面。VERSION・主の比較と、閉じた状態で始まる詳しい表示。
    bool versionPage() const noexcept;
    static constexpr int versionPageRows = 28;  // 広い画面の詳しくと VERSION BLIND の段
    juce::String versionTab { "v-tone" };

    bool selectionVisible (const juce::ComboBox&) const;
    // B and C while they cannot be heard: dimmed, with the reason on hover and after a click, and
    // the guide in the comparison's place when neither can (HyphaReferenceGuide.cpp).
    void syncSourceButtons();
    bool explainUnavailable (bool version);
    void paintSourceHints (juce::Graphics&) const;
    void layoutSelectionReadouts();
    void syncSelectionControl (juce::ComboBox&, const std::vector<SelectionOption>&,
                               const juce::String& selectedId);
    static juce::String selectedOptionId (const juce::ComboBox&, const std::vector<SelectionOption>&);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Component)
};
}
