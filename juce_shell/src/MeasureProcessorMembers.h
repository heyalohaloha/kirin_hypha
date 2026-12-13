// Included inside the processor class. POST owns the non-RT display.
#if ! KIRIN_HYPHA_PRE_DISPLAY
    bool measureDisplayOwnerInitialised = false; // non-RT POST service only
    KirinMeasureDisplayOwner* measureDisplayOwner = nullptr;
    KirinMeasureDisplayOwner* measureSoundOwner = nullptr;
    std::uint64_t soundPairTicket {}, soundFormat {};
    KirinMeasureDisplayOwner* measureFileOwner() noexcept
    {
        return measureModePreference() == 1u ? measureSoundOwner : measureDisplayOwner;
    }
#endif
