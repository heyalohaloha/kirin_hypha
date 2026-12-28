#pragma once
#include "HyphaNamedMatchToastScope.h"
#include "HyphaChainReadoutCadence.h"
#include "HyphaRecordBindingNotice.h"
#include "HyphaKirinPopupMenu.h"
#include "HyphaLocalBlindReturnIntent.h"
#include <memory>
#include <array>
#include <limits>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "HyphaOutputOwnershipText.h"
#include "HyphaAfterTailWait.h"
#include "HyphaAnalysisNavigation.h"
#include "HyphaEditorResizeGrip.h"
#include "HyphaEditorSizeConstrainer.h"
#include "HyphaFeedbackStrip.h"
#include "HyphaSignalMuteNotice.h"
#include "HyphaHelpLineBar.h"
#include "HyphaReferenceAppPickerGuide.h"
#include "HyphaReferenceEntryChoice.h"
#include "HyphaMeasurePreGuide.h"
#include "HyphaMeasureOpen.h"
#include "HyphaMeasureSaveSheet.h"
#include "HyphaHoverHelpPreference.h"
#include "HyphaKeysPanel.h"
#include "HyphaObservatoryView.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTextButton.h"
#include "HyphaTextLookAndFeel.h"
#include "HyphaTheme.h"
#include "HyphaTimePageNavigation.h"
#include "HyphaTooltipLookAndFeel.h"
#include "HyphaUiPreferences.h"
#include "HyphaWatchTransientView.h"
#include "HyphaUnavailableReason.h"
#include "HyphaWidgets.h"
#include "appearance/AppearanceService.h"
#include "update/UpdateChecker.h"
#include "HyphaPostEditorComponents.h"
#if defined (KIRIN_HYPHA_U07Q)
 #include "u07q/EditorControls.h"
#endif
// B-054: full UI rebuild to egui parity (crates/hypha_pre/editor.rs + hypha_post/editor.rs +
// hypha_gui). 300×200 mycelium-textured panel. No measurement logic lives here (R-12 / R-22):
// the editor only formats values the Rust engine produces. palette.rs is the colour source of
// truth (no new colours hardcoded). No red / pure white (#ffffff) / neon (品位原則 / G-72-10).
//
// PRE/POST share the Observatory. The editor refreshes producer snapshots and control state; all
// visible measurement rendering is owned by the Observatory and its analysis bodies.
namespace hypha::measure_face::auto_comparison { struct Run; struct Intent; struct ReadOnlyRun; struct Curve; }
class KirinHyphaEditor : public juce::AudioProcessorEditor,
                         private juce::Timer
{
public:
    explicit KirinHyphaEditor (KirinHyphaProcessorBase&);
    ~KirinHyphaEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    // 300% 以上は、指している項目の説明を足元に出す（PluginEditorHelpLine.cpp）。`point` はエディターの座標。
    // wholeRow：足元の段の全幅（図・値・タブ）か、左の状態の所だけ（足元のボタン）か。出さないときは空。
    struct HelpLine { juce::String text; bool wholeRow = false; juce::String mark {}; };
    HelpLine helpLineAt (juce::Point<int> point);
    // The shown status told whole, when it has more to say (the live comparison's cause, then
    // what plays now and how to go on); empty otherwise.
    juce::StringArray statusStory() const;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    // The window's keys (PluginEditorShortcuts.cpp): a key it does not use goes back to the host.
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;
    // Esc offered by the host before its own command for it (JUCE patch 0015); true keeps it here.
    bool kirinHostKeyOffered (const juce::KeyPress&, bool isKeyDown) override;
    void focusLost (FocusChangeType) override;
    void focusOfChildComponentChanged (FocusChangeType) override;
private:
    void setEditorPresentationRate (int hz);
    void syncEditorPresentationCadence (bool showing);
    int editorPresentationHz {}; // message thread; no effect on processor or Watch
#include "PluginEditorShortcutMethods.h"
    hypha::shortcuts::HeldKeys heldShortcutKeys;
    hypha::shortcuts::OfferedEscape offeredEscape;
    juce::Component::SafePointer<juce::Component> keysFocusReturn;
    bool keysOpenedInBlind = false;
    bool helpLineActive() const;
    void updateHelpLine();
    // The window, rows, marks and headers are TextLookAndFeel's one Kirin Select drawing; this
    // look only chooses the native menu font, which carries Japanese (INV-S40).
    using PairMenuLookAndFeel = hypha::kirin_popup::LookAndFeel;
    void timerCallback() override;
    void publishWatchWindow (bool showing, hypha::watch::Cause = hypha::watch::Cause::host);
    void publishUserWatchView();
    bool watchRestoredView = false; std::uint8_t watchUserTimeRange = 255;
    std::uint64_t watchWindowId = 0;
    #include "WatchRequestEditorApi.h"
    // A language change lays the whole editor out again (PluginEditorLanguage.cpp).
    void syncLanguage (bool layOutOnChange = true);
    void applyLanguage();
    void addLanguageMenu (juce::PopupMenu&) const;
    bool handleLanguageMenu (int result);
    unsigned int appliedLanguageRevision = 0;
    hypha::ui_write::Receipt pendingLanguageWrite, pendingHoverHelpWrite, pendingVuWrite;
    void reportPreferenceWrites(); void updatePre();
    void updatePost();
    void refreshObservatory();
    void refreshComparisonNotice (const KirinObservatoryFrame&);
    void refreshTimeSnapshot();
    double nextTimeSnapshotMs = 0.0;
    void saveFrozenObservatoryCapture (hypha::capture::Snapshot);
    void applyPresentationContext();
    // Beyond 300% the Observatory is the Inspection View magnified; its children lay out at the
    // logical 900 x 600, so they take their presentation from the viewport, not the window.
    hypha::presentation::Context logicalPresentationContext() const;
    // The size rule for the display the editor is on: free 3:2 up to 300%, then the magnified steps
    // on whole device pixels that fit the display (HyphaEditorSizeConstrainer.h).
    void updateResizeLimits();
    hypha::EditorSizeConstrainer sizeConstrainer;
    // The corner a user drags where the host has no window frame for it (HyphaEditorResizeGrip.h);
    // shown whenever the editor may be resized.
    hypha::EditorResizeGrip resizeGrip { this, &sizeConstrainer };
    hypha::SignalMuteNotice signalMuteNotice;
    hypha::HelpLineBar helpLineBar; // the help line over the footer at 300% and above
    hypha::KeysPanel keysPanel;     // MENU > KEYS, or F
    void configureNavigationActions();
    void requestObservatoryDomain (hypha::observatory::Domain);
    void requestObservationTarget (hypha::observatory::ObservationTarget);
    void configureMeterContext();
    void requestMeterSessionReset();
    void performMeterSessionReset();
    void requestPeakClipClear();
    void setObservatoryDomain (hypha::observatory::Domain domain);
    void beginObservatoryCapture();
    void chooseObservatoryCapture (int width, int height);
#if KIRIN_HYPHA_GUIDE_TRANSPORT
    void attachObservatoryCapture (
        int width, int height, const hypha::pre_display::WorkReference& expectedWork);
#endif
    hypha::capture::DisplayMetadata availableCaptureMetadata() const;
    hypha::capture::Snapshot freezeObservatoryCapture (int width, int height);
#if ! KIRIN_HYPHA_PRE_DISPLAY
    using AnalysisPage = hypha::analysis_navigation::Page;
    void requestTimePage (AnalysisPage page);
    void setAnalysisPage (AnalysisPage page);
    void leaveDrumOutsideTrack(); // Normalize stale DRUM to HISTORY without a notice.
    void configureSharpnessAnalysis (int pairStatus);
    void configureSpectrumAnalysis();
    hypha::analysis::Demand desiredAnalysisDemand() const noexcept;
    bool analysisSurfaceShowing() const noexcept;
    bool externalAnalysisBodyShowing() const noexcept;
    void updateAnalysisBodyPresentation();
    void syncAnalysisDemand();
    void refreshDrumSnapshots (bool liveInput);
    juce::String refreshAnalysisOwnerLabel (bool liveInput);
    void clearAnalysisOwnerLabel();
    hypha::analysis_presentation::Gate<juce::String> analysisOwnerLabel;
    std::array<hypha::analysis_presentation::Gate<int>, 5> analysisLineGates;
    int analysisLineMode = -1;
    bool analysisOwnerReadBusy = false, analysisLineReadBusy = false;
    hypha::analysis_presentation::Source analysisLastPresentedSource {};
    std::array<hypha::analysis_presentation::Gate<int>, 3> attackReadGates;
    std::array<bool, 3> attackReadBusy {};
    hypha::analysis::Demand analysisLineDemand {};
    hypha::analysis_presentation::Decision analysisLineDecision (int mode, hypha::analysis_presentation::Source, hypha::analysis_presentation::Status, bool active);
    double nextDrumSummaryMs = 0.0;
    std::unique_ptr<KirinAttackNavigationV2> drumNavigation;
    std::unique_ptr<KirinAttackBandSummaryV2> drumSummary;
    std::vector<KirinSnapshotEventKey> drumNavigationKeys;
    void configureSpectrumCallbacks();
    std::uint64_t spectrumAuthorityTicket = 0, spectrumEngineGeneration = 0;
    std::uint64_t sharpAuthorityTicket = 0, sharpEngineGeneration = 0;
    void updateTimePageNavigation();
    void cycleSpectrumSize();
    void updateSpectrumSizeControl();
    void configureReferenceAudition();
    void showReferenceInformationMenu();
    void layoutReferenceAudition();
    void refreshReferenceAudition (const KirinObservatoryFrame&, bool frameAvailable, int observedPairState = -1);
    void wireReferenceRoles();  // B（REF）の押し方と B の曲・B SET（PluginEditorReferenceRoles.cpp）
    void applyReferenceRoles (hypha::reference_ui::State&, const hypha::reference_audition::Snapshot&);
    bool ensureReferenceRoom();
    // REF の C・V・VERSION BLIND が 900 x 600 に広げた大きさは利用者の物ではない。戻る大きさを覚えて保存しない。
    juce::Point<int> referenceReturnSize, referenceHeldSize;
    bool referenceReturnOnBlindEnd = false, referenceBlindSeen = false;
    bool referenceHoldsEditorSize() const noexcept
    { return ! referenceReturnSize.isOrigin() && getWidth() == referenceHeldSize.x && getHeight() == referenceHeldSize.y; }
    void releaseReferenceRoom (bool referenceBlind);
    double referenceRematchUntil = 0.0, referenceRematchNextAt = 0.0;  // 待たせた C の MATCH（2026-10-31）
    juce::String referenceRematchKey;  // 押した C の選択と再生の意図（役・Check・Cue・選択の世代）
    juce::String referenceRematchTarget() const;
    void serviceReferenceRematch();
    void armCheckRematch (const hypha::reference_audition::Snapshot& runtime, const hypha::reference_audition::Snapshot& check);
    bool referenceRematchQuiet = false;  // 押した MATCH ではなく、窓がたまった時の合わせ直し
    std::shared_ptr<const hypha::reference_audition::VisualTimeline> referenceSwitchTimeline;
    double referenceSwitchHoldUntilMs = 0.0;
    void showMeterReferenceMenu();
    // A host may put the widened window back (REAPER's FX chain). The page-opened notice waits for a
    // tick 0.2 s later, only for the press it answers (its role, selection and page, no later notice).
    // 2026-10-03（R-12）：上限超えの MATCH を、承認して A を下げて合わせる（PluginEditorReferenceLowerA.cpp）。
    void approveOfferedLowerA (const hypha::reference_audition::LowerAOffer&);
    void applyReferenceLowerA (hypha::reference_ui::State&, const hypha::reference_audition::Snapshot&);
    bool returnReferenceLevelIfHeld();
    int referenceHeldTenthsDb() const;
    hypha::reference_ui::PreparationWatch referencePreparationWatch; hypha::reference_ui::ReferenceGuideIntent referenceGuideIntent;
    hypha::reference_audition::VersionIdentity referenceVersionIdentity; double referenceIdentifyAtMs = 0.0; hypha::reference_audition::AutoVersionChooser referenceAutoChooser, referenceAutoMark; juce::String referenceAutoMarkId;
    void configureLocalBlindProduct();
    void openLocalBlindProduct();
    void beginLocalBlindProductCapture();
    void closeLocalBlindProduct();
    void refreshLocalBlindProduct();
    void returnFromLocalBlindSize();
    void returnToHeldSize (juce::Point<int>& held);
    void layoutLocalBlindProduct();
    void setLocalBlindIsolation (bool active);
    void configureLiveBlind();
    void performComparisonShortcut (hypha::shortcuts::Command);
    void stepTimePage (int direction);
    bool blindRunning() const;
    hypha::blind_ui::ScreenComponent* activeBlindScreen();
    void requestBlindStart();
    void requestBlindSource (int source);
    void requestBlindReveal();
    void requestBlindEnd();
    void addLiveCompareMenu (juce::PopupMenu&, bool recordActive);
    bool handleLiveCompareMenu (int result);
    void openLiveBlind (std::optional<std::uint64_t> waitedTicket = std::nullopt);
    void refreshLiveBlind();
    void configureLiveCompare();
    void showCandidateCompareMenu();
    void confirmCandidateCompare (const juce::String& pre2, std::uint64_t ticket);
    void startCandidateConfirmed (const juce::String&, std::uint64_t, bool waitForReturn = true);
    void requestListenStart();
    const char* liveCompareEntryRefusal (bool blind) const; // why LISTEN / A/B (or BLIND) cannot open now
    void requestListenSelect (bool pre);
    void requestListenMatch();
    void requestListenAutoMenu();
    void requestListenEnd();
    void requestNormalLevelReturn();
    bool refreshLiveCompare(); // true only when this refresh published a new fault notification
    void chooseLiveCompareMatch (const hypha::live_compare::MatchPlan&);
    void applyLiveCompareChoice (const hypha::live_compare::MatchPlan&, hypha::live_compare::MatchChoice, int attempt = 0); std::function<void()> liveMatchRetry; // next tick
    bool monitorLiveCompareOffset (const hypha::live_compare::Status&, double now);
    void matchLiveCompare (std::uint64_t menuGeneration = UINT64_MAX);
    void chooseLiveCompareFollow();
    void handleLiveCompareFollowChoice (int result);
    void handleLiveCompareMatchChoice (const hypha::live_compare::MatchPlan&, int result);
    void followLiveCompare (const hypha::live_compare::Status&, double now);
    void stopLiveCompareAuto (const juce::String& notice);
    double liveCompareStartAfterReturnUntil = 0.0;  // INV-LC14：RETURN してから始める LISTEN の押し
    KirinWatchChainAbV1 chainWatchMenu {};
    double chainWatchMenuUntil = 0.0; uint64_t chainWatchMenuTicket = 0;
    juce::String liveCompareStartAfterReturnCandidate; // PRE2 for this unsaved, confirmed press
    juce::String liveCompareStartAfterReturnKey;     // 押したときの組み（PRE が替われば捨てる）
    bool liveCompareStartAfterReturnBlind = false;   // その押しが BLIND（false は LISTEN）
    std::uint64_t liveCompareStartAfterReturnTicket = 0;     // 押したときの復元・組みの世代（開始の入口まで渡す）
    std::optional<std::uint64_t> liveCompareStartPressed;    // 待たせた押しを始めるあいだだけ持つ
    void serviceLiveCompareStartAfterReturn();
    hypha::live_compare_ui::AfterTailWait afterTail; // V, C or B after the A/B tail
    bool waitsForAbTail (hypha::output_owner::Activity, hypha::live_compare_ui::AfterTail);
    void serviceAfterTailPress();
    void dropReferenceAfterTail() noexcept;
    bool refreshAnalysisViews (bool alive, int signalState, bool recording,
                               bool acknowledged, bool presetAvailable,
                               int pairStatus);
#endif
    // JUCE submenus return their leaf ID to the same operations callback.
    static constexpr int jungleModeMenuAction = 13;
    static constexpr int languageEnglishAction = 30, languageJapaneseAction = 31;
    static constexpr int signalStartAction = 50, signalStopAction = 51, signalReleaseAction = 52;
    static constexpr int openSignalSetupAction = 53;
    static constexpr int chainFooterMenuAction = 690; // information menu, POST only
    juce::String chainFooterText; hypha::chain_timing::FooterCadence chainFooterCadence; // POST only
    void refreshWatchSnapshot();
    uint8_t refreshRecordPhase();
    void showCandidateMenu();
    void refreshPairPreview (bool demand);
    void selectPairPreview();
    void unpairAutomaticNotice();
    hypha::pair_preview::Ticket pairPreview;
    KirinPairPreviewValue pairPreviewShown {}, pairPreviewPainted {}, pairPreviewPressed {};
    bool pairPreviewWasFocused = false;
    double pairPreviewPressedAt = 0, pairPreviewRefreshAt = 0, pairPreviewNextDemandAt = 0;
    double pairPreviewRetrySeconds = 1.05;
    std::uint64_t pairPreviewObservedGeneration = 0;
    void showOperationsMenu (juce::Component* bufferAnchor = nullptr);
    void requestSignal (hypha::signal_measure::NativeCallback::UserAction, std::uint64_t, std::uint64_t);
    juce::PopupMenu operationsMenu (const KirinHyphaProcessorBase::DeviceBufferMenu&); static int operationsMenuRoute (int result);
    void showTimeRangeMenu();
    void applyMeterContextChoice (hypha::meter_context::MeterContext);
    void showDomainMenu();
    void showSizeMenu();
    void showGuideInformationMenu();
    void showFeedbackInformationMenu();
    void handleOperationsMenu (int result);
    void openProductFeedback();
    void showInformationMenu();
    juce::PopupMenu informationMenu();
    void handleInformationMenu (int result);
    static constexpr int osTrialMenuFirst = 51073;
    enum class OsTrialMenuPlace { note, attach, guide, count };
    void addOsTrialMenuItem (juce::PopupMenu&, bool osOwned, OsTrialMenuPlace) const;
    bool handleOsTrialMenu (int result);
    bool informationBlockedByBlind() const;
    void configureUpdateChecking();
    void refreshUpdateChecking();
    void addUpdateCheckMenu (juce::PopupMenu&) const;
    bool handleUpdateCheckMenu (int result);
    std::shared_ptr<hypha::update::Checker> updateChecker;
    double nextUpdateSnapshotAt = 0.0;
    std::uint64_t manualUpdateToken = 0, updatePreferenceToken = 0;
    bool requestedUpdatePreference = false;
    void handleCandidateMenu (int result,
                              const juce::Array<KirinHyphaProcessorBase::PreCandidate>& candidates);
    static PairMenuLookAndFeel& pairMenuLookAndFeel();
    void showToast (const juce::String& msg);
    void showToast (const juce::String& msg, hypha::live_compare_ui::NamedMatchToastScope scope);
    juce::String scopedMatchToastText();
    void showAutomaticNotice (const juce::String& text, bool showing = true); // a change Hypha made by itself
    bool automaticNoticeMayShow() const;
    // 押した操作を、出力の持ち主の表（processor と同じ答え）で先に確かめる。断るなら理由を言って true（R-28）。
    // live 比較が断りの元なら、先に live 比較を読み直す（新しい中断の知らせを断りの文で隠さない：INV-LC21）。
    bool outputRefused (hypha::output_owner::Activity activity)
    {
        const auto decision = processorRef.outputDecision (activity);
        if (! decision.refused()) return false;
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        if (hypha::output_owner::liveCause (decision.cause)) refreshLiveCompare();
       #endif
        showRefusal (hypha::output_owner::refusalText (decision.reason));
        return true;
    }
#if ! KIRIN_HYPHA_PRE_DISPLAY
    juce::String liveCompareWarningText() const { return liveCompareWarning; }
#else
    juce::String liveCompareWarningText() const { return {}; }
#endif
    void updateFeedback (double now, bool recordBanner, const juce::String& persistentError);
    void layoutBodyAndFeedback(); void orderFrontOverlays(); // 手前の順はここだけで決める
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    void placeReferenceStatus();  // 300% の B・C・V の状態の行を足元の段へ
   #endif
    juce::String instanceId8() const; // first 8 chars of instance_id (empty-name fallback)
    double nowSecs() const { return juce::Time::getMillisecondCounterHiRes() * 0.001; }
    void commitEditorSizeStateIfSettled (bool force);
    void refreshAppearance();
    void requestJungleChoice (bool enabled);
    void releaseAppearanceVisibility();
    KirinHyphaProcessorBase& processorRef;
    // Static surface material is cached as images while this editor is open (HyphaMaterialCache.h).
    hypha::material_cache::Lifetime materialCache;
    // JUCE labels, buttons and the NOTE dialog in the current language; declared before every
    // component that uses it, so it outlives them.
    hypha::TextLookAndFeel textLookAndFeel;
    const bool isPost;
   #if ! defined (KIRIN_HYPHA_U07Q)
    bool stoppedAuMeasurePreparationLease = false;
   #endif
    juce::Component scaleRoot;
    hypha::observatory::View observatoryView;
#if defined (KIRIN_HYPHA_U07Q)
    hypha::u07q::EditorControls qualificationControls;
#endif
    hypha::MyceliumBackground bg;
    hypha::StatusLed          led;
    hypha::EditableName       nameField; hypha::pair_labels::BadgeNameCache<juce::Array<KirinHyphaProcessorBase::PreCandidate>> badgeNames; // PRE name / POST exact-pair selector
    #include "PluginEditorMissingPairRepairMembers.h"
    hypha::FeedbackStrip      feedbackStrip;              // compact sizes: toast > persistent error > Recording
    std::unique_ptr<juce::FileChooser> captureChooser, measureFileChooser;
    std::uint64_t measureFileRequest {}, measureFileChosenPresentation {};
    hypha::measure_open::SavedResultNotice measureSavedNotice;
    hypha::measure_open::SaveSheet measureSaveSheet;
    hypha::measure_file::MeasureFileWorker measureFileWorker; // the local MEASURE save runs off the message thread
    std::uint64_t measureSavedModeGeneration {}, measureSavedAuthority {};
    void configureMeasureSavedNotice();
    void layoutMeasureSavedNotice();
    void chooseMeasureResultFile (std::uint64_t presentation);
    void completeMeasureResultFile (std::uint64_t request, std::uint64_t presentation,
                                    std::uint64_t modeGeneration, std::uint64_t authority, bool automatic, const juce::File& selected);
    void pinMeasureAbResult (std::uint64_t token, std::uint8_t slot);
    void cancelMeasureResultFile(); void serviceMeasureFileWrite();
    void refreshMeasureSound (const KirinObservatoryFrame*, int);
    #include "MeasureBackupEditorMembers.h"
    #include "measure/AutoComparisonEditorMembers.h"
    std::unique_ptr<juce::AlertWindow> meterResetDialog, infoDialog;
    hypha::capture::PrivacyOptions capturePrivacy;         // editor-lifetime, private by default
    hypha::PairDropdownButton pairDropdown;                // POST: vector arrow / candidate / All Stop
    hypha::measure_face::PreGuide measurePreGuide;
#if ! KIRIN_HYPHA_PRE_DISPLAY
    hypha::live_compare_ui::MatchChoicePopup matchChoicePopup;
    hypha::HyphaTextButton    spectrumToggle { "" };        // POST: meters / Analysis page
    hypha::TimePageNavigation timePageNavigation;            // Compact cycle / Observatory tabs
    hypha::HyphaTextButton    spectrumSizeToggle { "" };    // POST Analysis: 100/125/150/200/300 percent
    hypha::SpectrumComponent  spectrumView;                 // POST-only signed difference plot
    hypha::PerceptualComponent perceptualView;               // paired POST-minus-PRE Sharpness
    hypha::AbsoluteComponent absoluteView;                    // POST-only absolute observation timeline
    hypha::AttackComponent attackView;         // POST ATTACK product view
    hypha::reference_ui::Component referenceView; // POST-only Kirin OS prepared A/B
    hypha::reference_ui::AccessPanel referenceAccessView;
    hypha::reference_ui::EntryChoice referenceEntryChoice; // PluginEditorReferenceEntry.cpp
    void layoutReferenceEntry (bool appNeedsTwoMix, bool problem);
    void layoutReferenceBody (juce::Rectangle<int>);
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL)
    hypha::reference_ui::AppEntry referenceAppEntry;
    hypha::reference_ui::AppPickerAfterEndGuide referenceAppPickerGuide;
   #endif
    hypha::local_blind_ui::Component localBlindView;
    hypha::live_blind_ui::Component liveBlindView;
    hypha::blind_ui::ScreenComponent versionBlindView { "version-blind" };  // REF の VERSION BLIND（LIVE BLIND と同じ画面）
    hypha::reference_ui::VersionBlindNotice versionBlindNotice;  // VERSION BLIND の操作の失敗（Blind の画面が言う）
    juce::uint32 versionBlindNoticeUntil = 0;
    bool pressVersionBlind (bool approveLower = false);
    std::uint64_t displayedBlindId = 0;
    hypha::reference_audition::ReferenceStartIntent::Press displayedBlindPress;
    bool liveBlindOpen = false;
    bool liveCompareFinishingSeen = false;
#endif
    hypha::TooltipLookAndFeel tooltipLookAndFeel;
    hypha::HoverHelpTooltipWindow tooltip { this, 550 };    // user-level, bounded hover help
    // A click on a control that cannot be used now says why (HyphaUnavailableReason.h).
    hypha::unavailable::ClickReasons unavailableClicks { [this] (const juce::String& reason) { showActionRefusal (reason); } };
    hypha::observatory::Domain observatoryDomain = hypha::observatory::Domain::level;
    size_t observatorySizeIndex = 0;
#if ! KIRIN_HYPHA_PRE_DISPLAY
    AnalysisPage analysisPage = AnalysisPage::meters;
    std::uint32_t seenLegacyTimeRestore = 0;
    bool sharpnessUsesAbsolute = false;
    KirinAttackEventBatch cachedAttackEvents {};
    KirinAttackWaveformBatch cachedAttackWaveform {};
    KirinAttackDetailBatch cachedAttackDetails {};
    KirinAttackWaveformBatch cachedAttackPreWaveform {};
    KirinAttackDetailBatch cachedAttackPreDetails {};
    KirinAttackPairEventBatch cachedAttackPairEvents {};
    KirinAttackStats cachedAttackStats {};
    KirinAttackBandBatch cachedAttackBand {};
    KirinAttackBandSummary cachedAttackBandSummary {};
    std::int64_t cachedAttackLatest = -1;
    std::uint32_t cachedAttackRate = 0;
    std::uint64_t cachedAttackGeneration = 0;
    juce::Point<int> localBlindReturnSize;
    bool localBlindOpen = false;
    double localBlindPresentationAt = -1.0;
    hypha::local_blind_ui::ReturnIntent localBlindReturnIntent;
    bool localBlindPreflight = false;
    struct LocalBlindUnderlyingState
    {
        juce::Component::SafePointer<juce::Component> component;
        bool accessible = true;
        bool enabled = true;
        bool restoreEnabled = false;
    };
    std::vector<LocalBlindUnderlyingState> localBlindUnderlyingStates;
    bool liveCompareMatched = false;
    bool liveCompareLimited = false;
    bool liveCompareInterruptSeen = false;
    bool liveCompareActiveSeen = false;
    #include "PluginEditorLiveCompareStateMembers.h"
    juce::String referenceSetsIssueShown;    // Kirin OS のセットの一部を読めなかったことを一度だけ知らせる
    juce::String liveCompareWarning;
    juce::StringArray liveCompareStory; // its cause and its next step, for the help line and the status window
    double liveComparePreWaitUntil = 0.0;
#endif
    int    floraY      = 0;       // y of the flora separator line
    juce::Rectangle<int> titleArea;
    bool   prevAck     = false;
    double bannerUntil = 0.0;
    bool automaticPairNotice = false;
    juce::String automaticPairNoticeId;
    double toastUntil  = 0.0;
    hypha::live_compare_ui::NamedMatchToastScope namedMatchToastScope;
#include "PluginEditorSizeNoticeMembers.h"
    KirinWatchDisplay observatoryWatchDisplay {};
    bool haveObservatoryWatchDisplay = false;
    std::array<KirinChainPoint, KIRIN_CHAIN_CAPACITY> chainPoints {};
    hypha::analysis_presentation::Gate<int> soundPresentationGate;
    KirinMeterSession soundPresentationMeter {};
    std::uint64_t soundPresentationBinding = 0, soundPresentationBindingGeneration = 0;
    bool soundPresentationBusy = false;
    hypha::analysis_presentation::Source soundLastPresentedSource {};
    std::uint64_t comparisonObservedGeneration = 0;
    std::uint64_t comparisonActionAfterGeneration = 0;
    bool comparisonActionAwaitingResult = false;
    double comparisonPreInactiveSince = 0.0; // a starting PRE is not called stopped at once
    juce::String waitingPairKey() const;
    void dropWaitingRequests();    // 隠す・Stop・組み／state の変更・別の試聴で、まだ始めていない要求を捨てる
    uint8_t comparisonNoticeReason = KIRIN_COMPARISON_REASON_NONE;
    std::uint64_t analysisOwnerToken = 0;
    KirinRecordDisplay cachedRecordDisplay {};
    bool haveRecordDisplay = false;
    hypha::record_ui::WavNoticeFreshness recordWavBinding;
    std::uint64_t observedHostProcessHeartbeat = 0;
    double observedHostProcessHeartbeatAt = 0.0;
    hypha::appearance::Snapshot appearanceSnapshot;
    bool appearanceVisibleRegistered = false;
    bool appearanceApplyPending = false;
    std::uint64_t appearanceActionAwaited = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KirinHyphaEditor)
};
