// Included inside the public portion of the processor class. Non-RT POST only.
    std::uint64_t measureFilePresentation() noexcept;
   #if ! KIRIN_HYPHA_PRE_DISPLAY && ! defined (KIRIN_HYPHA_U07Q)
    std::vector<std::string> autoBackupTags() const; // message thread: this instance's own backups
    bool autoBackupWritten (std::uint64_t token) const noexcept
    {
        return token && measureBackupConfirmed == token;
    }
    bool autoBackupFailed (std::uint64_t token) const noexcept
    {
        return token && measureBackupFailed == token && measureBackupConfirmed != token;
    }
   #endif
    juce::String measureResultTime (std::uint64_t presentation) noexcept;
    // Date, DAW, format, sample rate and buffer of the offered result, for "View results".
    // SOUND and token 0 go on with measurePairStamp (of the reading, or of now).
    juce::StringArray measureResultContext (std::uint64_t presentation);
    juce::StringArray soundResultContext; // host part of the last accepted SOUND reading
    juce::StringArray soundPairStamp;     // the pair of that reading
    std::shared_ptr<void> keptResults;    // the editor's "View results" copies, across editor closes
    // POST, PRE, PRE id, project and connection generation of one moment, read together.
    juce::StringArray measurePairStamp() const;
    std::uint8_t prepareMeasureFile (std::uint64_t presentation, std::uint64_t& request);
    void cancelMeasureFile (std::uint64_t request) noexcept;
    std::uint8_t freezeMeasureFile (std::uint64_t request, std::uint64_t presentation,
                                    hypha::measure_file::FrozenMeasureFile&);
    void noteCurrentAutoFileWritten (std::uint64_t token, std::uint64_t takeScope) noexcept
    {
#if ! KIRIN_HYPHA_PRE_DISPLAY
        if (token != 0 && measureModePreference() == 0 && measureFilePresentation() == token)
            autoWrittenPresentation = { token, takeScope };
#else
        juce::ignoreUnused (token, takeScope);
#endif
    }
    std::uint64_t savedAutoFileFor (std::uint64_t token) const noexcept
    {
#if ! KIRIN_HYPHA_PRE_DISPLAY
        if (token != 0 && measureModePreference() == 0 && autoWrittenPresentation.token == token
            && autoWrittenPresentation.takeScope == restoreOrPairTicket())
            return token;
#else
        juce::ignoreUnused (token);
#endif
        return 0;
    }
