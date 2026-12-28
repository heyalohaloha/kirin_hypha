   #if ! KIRIN_HYPHA_PRE_DISPLAY
    bool restoringBlindRoom = false;
    std::uint64_t blindRoomRequestedId = 0;
   #endif
    double editorSizeLastChangedAt = 0.0;
    bool editorSizePersistenceReady = false, editorSizeStateDirty = false;
    // The size this editor last wrote. A relayout at that same size (a page or VU change while a
    // restored state waits to be applied) must not write it back over the restored size.
    hypha::observatory::EditorSize editorSizeWritten {};
    std::uint32_t editorSizeStoredStamp = 0; // Raw preference, before the display limits it.
    void applyObservedEditorSize (std::uint32_t stamp, hypha::observatory::EditorSize size);
    // Local Blind holds the editor at 900 x 600 for a while; that size is not the user's to save.
    bool blindHoldsEditorSize() const noexcept
    {
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        return ! localBlindReturnSize.isOrigin() || referenceHoldsEditorSize()
            || restoringBlindRoom || (displayedBlindId != 0 && (getWidth() < 900 || getHeight() < 600));
       #else
        return false;
       #endif
    }
    // 押した操作が断られた・始まらなかった理由は、部品の説明より先に 6 秒見せる（PluginEditorHelpLine.cpp）。
    static constexpr double refusalSeconds = 6.0;
    void showRefusal (const juce::String& english);
    void showRefusal (const juce::String& english, hypha::live_compare_ui::NamedMatchToastScope scope);
    void showResult (bool done, const juce::String& english) { done ? showToast (english) : showRefusal (english); }
    void showActionRefusal (const juce::String& english);
    void holdRefusal();
    void endRefusal();
    bool refusalHeld() const { return juce::Time::getMillisecondCounterHiRes() * 0.001 < refusalUntil; }
    bool pointsAtStatus (const juce::Component*);
    void holdIfAuditionNotStarted();
    void followAuditionRefusal (std::uint64_t intent);
    double refusalUntil = 0.0;
    juce::String refusalShown; // 足元に出した断りの字（次の押しで下げる）
    // 自動の知らせは、足元の断りを上書きせず、断りが終わってから出す。
    juce::String noticeAfterRefusal;
    bool refusalOnStatus() const { return refusalHeld() && refusalShown.isNotEmpty() && toastText == refusalShown; }
    bool showFollowupNotice (const juce::String& english);
    void sayNoticeAfterRefusal (double now);
    void noteMeasureFileSaved (const hypha::measure_file::MeasureFileWorker::Intent&); // PluginEditorHelpLine.cpp
    std::uint64_t refusalIntent = 0;
    bool refusalIntentWaiting = false;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    hypha::reference_audition::PendingAuditionView refusedAsideShown {}; // 足元で知らせた答え
    juce::String refusedAsideNotice; // その知らせの字。答えが終わったら下げる
    std::optional<hypha::reference_audition::PendingAuditionView> refusedMainShown; // 状態の行に立っている答えを足元でも言った時
    void sayReferenceAnswer (const hypha::reference_audition::Snapshot&, const juce::String& english);
    void followRefusedAside (const hypha::reference_audition::Snapshot&);
    // 押しが捨てる待ち（C の MATCH・LISTEN・A/B の後の押し）。macOS に断られた押しは何も捨てない。
    struct WaitingPresses { double rematch = 0.0, listen = 0.0; hypha::live_compare_ui::AfterTailWait tail; };
    WaitingPresses takeWaitingPresses();
    void keepWaitingPresses (const hypha::reference_audition::Snapshot&, int slot, WaitingPresses);
   #endif
    std::unique_ptr<juce::FileChooser> diagnosticChooser;
    void saveDiagnosticCode (hypha::fault::Id);
    juce::String faultAction (hypha::fault::Id, bool press);
    void observeFaults (const juce::String& persistent);
    juce::String toastText;
    juce::StringArray pendingAutomaticNotices;
    juce::String shownNotice; bool feedbackRead = false; // what the notice line shows now; read once yet
    double pathAnomalyUntil = 0.0;        // B-128 (G-115-371 D3): restore identity anomaly latch
    juce::String pathAnomalyText;         //   drained 文言を fade まで保持
