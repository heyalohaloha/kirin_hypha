// Included in KirinHyphaEditor; UI has its own short-lived command queue.
    std::uint64_t previousAutoCopyOffer() const;
    void showPreviousAutoCopy (std::uint64_t offered);
    void closeMeasureBackupDialog();
#if ! KIRIN_HYPHA_PRE_DISPLAY && ! defined (KIRIN_HYPHA_U07Q)
    std::shared_ptr<hypha::measure_backup::Worker> measureBackupUi;
    std::unique_ptr<juce::FileChooser> measureBackupChooser;
    std::unique_ptr<juce::AlertWindow> measureBackupDialog;
    std::uint64_t measureBackupNoticeToken {}, measureBackupMode {}, measureBackupAuthority {};
    bool measureBackupScanned = false;
    struct HistoricalCopyNotice
    {
        juce::File destination;
        hypha::measure_file::WriteReceipt receipt;
        std::uint8_t status;
        std::uint64_t choice;
    };
    hypha::measure_open::SavedResultNotice measureBackupHistoricalNotice { true };
    std::optional<HistoricalCopyNotice> measureBackupHistoricalReceipt;
    std::uint64_t measureBackupHistoricalChoice {}, measureBackupHistoricalDisplayed {};
    bool measureBackupHistoricalAuto = false, measureBackupHistoricalExplicit = false;
    bool manualMeasureSaveOwnsView() const;
    bool matchingHistoricalCopyVisible (std::uint64_t choice) const;
    bool mayKeepHistoricalCopyNotice (bool scope) const;
    void presentHistoricalCopy (bool byChoice);
    void hideHistoricalCopyView();
    juce::File measureBackupExplicitDestination;
    std::uint64_t measureBackupReadMode {}, measureBackupReadAuthority {};
    bool canPresentPreviousBackup (bool sameScope) const;
    bool historicalBackupScopeCurrent() const;
    void updateHistoricalBackupNotice();
    bool measureBackupUiCurrent() const;
    void serviceMeasureBackupUi();
    void offerPreviousMeasureBackup (const std::string&);
#endif
