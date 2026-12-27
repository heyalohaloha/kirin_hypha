public:
    bool supportsDoublePrecisionProcessing() const override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool vst3ParameterBypassed() const noexcept;
private:
    bool handleEmptyVst3ParameterFlush (int frames, int channels, int actual, int outputs) noexcept;
    bool vst3EmptyFlushReported = false; // serialized callback state; reset at native prepare
    void preparePrecisionScratch (int frames, int channels);
    std::vector<float> precisionScratch;
    std::array<float*, 2> precisionPointers {};
    juce::AudioBuffer<float> precisionView;
    int precisionScratchFrames = 0, precisionScratchChannels = 0;
public:
    // Not precision: the Hybrid VU needle's audio-thread integration (HyphaVuLiveTap.h) is declared in
    // this split because PluginProcessor.h is at its line budget. The editor enables it only while a VU
    // is on screen and reads it at frame rate; prepareToPlay sizes it.
    hypha::space_live::LiveTap& spaceLive() noexcept { return spaceLiveTap; }
    hypha::hybrid_vu::LiveTap& vuLive() noexcept { return vuLiveTap; }
private:
    hypha::hybrid_vu::LiveTap vuLiveTap;
    // Owned by the serialized processBlock producer; never seen by the worker.
    hypha::hybrid_vu::Vu49SampleCheckpoints watchVu49;
    hypha::space_live::LiveTap spaceLiveTap;
public:
