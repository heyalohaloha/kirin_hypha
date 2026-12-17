// Included inside the public portion of the processor class. Non-RT POST only.
    std::uint64_t measureFilePresentation() noexcept;
    juce::String measureResultTime (std::uint64_t presentation) noexcept;
    std::uint8_t prepareMeasureFile (std::uint64_t presentation, std::uint64_t& request);
    void cancelMeasureFile (std::uint64_t request) noexcept;
    std::uint8_t writeMeasureFile (std::uint64_t request, std::uint64_t presentation,
                                   const juce::File& destination);
