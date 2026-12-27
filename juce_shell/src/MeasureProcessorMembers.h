// Included inside the processor class. POST owns the non-RT display.
#if ! KIRIN_HYPHA_PRE_DISPLAY
    bool measureDisplayOwnerInitialised = false; // non-RT POST service only
    KirinMeasureDisplayOwner* measureDisplayOwner = nullptr;
    KirinMeasureDisplayOwner* measureSoundOwner = nullptr;
    std::uint64_t soundPairTicket {}, soundFormat {};
   #if ! defined (KIRIN_HYPHA_U07Q)
    std::unique_ptr<hypha::measure_backup::Worker> measureBackupWorker;
    std::uint64_t measureBackupSubmitted {}, measureBackupConfirmed {}, measureBackupFailed {};
    void serviceAutoResultBackup();
   #endif
    std::uint64_t signalFilePair {}, signalFileFormat {}, signalFileRevision {};
    // Last fully written AUTO badge; message thread only and not serialized.
    struct { std::uint64_t token {}, takeScope {}; } autoWrittenPresentation;
    KirinMeasureDisplayOwner* measureFileOwner() noexcept
    {
        return measureModePreference() == 1u ? measureSoundOwner : measureDisplayOwner;
    }
#endif
