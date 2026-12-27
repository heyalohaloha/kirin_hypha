#pragma once
// REAPER and Cubase (ASIO-Guard) play ordinary VST3 tracks as prefetch (B-12202). The wrapper names
// such a block's transport, but only a realtime block witnesses a stop (patch 0020). Offline and a
// block without a ProcessContext report nothing.
void verifyVst3PrefetchTransport()
{
    using hypha::clock_source_contract::provenTransport;
    static_assert (provenTransport (1, true) == 0 && provenTransport (1, false) == 1);
    static_assert (provenTransport (2, true) == 2 && provenTransport (0, true) == 0);
    using Report = Processor::HostTransportReport;
    enum class Block { realtime, prefetch, offline, noContext };
    struct PrefetchHost : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setIsPlaying (playing); p.setTimeInSamples (position);
            p.setKirinAuxiliaryClockSource (1); p.setKirinAuxiliaryClockSamples (engine);
            p.setKirinVst3TransportContextPresent (block == Block::realtime || block == Block::prefetch);
            p.setKirinVst3StopContextPresent (block == Block::realtime);
            return p;
        }
        Block block = Block::realtime;
        bool playing = false;
        std::int64_t position = 0, engine = 960000;
    };
    struct Case { Block block; bool playing; Report report; bool provenStop, activePlayback; const char* why; };
    const Case cases[] {
        { Block::realtime, true, Report::playing, false, true, "realtime playback is reported" },
        { Block::prefetch, true, Report::playing, false, true, "prefetch playback is reported and usable" },
        { Block::realtime, false, Report::stopped, true, false, "a realtime stop is witnessed" },
        { Block::prefetch, false, Report::stopped, false, false, "a prefetch stop proves nothing" },
        { Block::offline, true, Report::absent, false, false, "offline reports nothing" },
        { Block::noContext, true, Report::absent, false, false, "no context reports nothing" },
    };
    // PRE shows its own final MAX TP after a stop, so it must witness the same stop as POST.
    for (const auto role : { Processor::Role::Pre, Processor::Role::Post })
    for (const auto& c : cases)
    {
        hypha::tests::ProductTestClock clock;
        PrefetchHost host;
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        auto owner = std::make_unique<Processor> (role); auto& processor = *owner;
        constexpr int frames = 1024;
        host.block = c.block; host.playing = c.playing;
        processor.setPlayHead (&host);
        processor.setNonRealtime (c.block == Block::offline);
        hypha::tests::prepareFixtureProcessor (processor, 48000, frames);
        juce::AudioBuffer<float> buffer (2, frames);
        juce::MidiBuffer midi;
        bool active = false;
        // The measure thread publishes the heartbeat; give it a bounded number of real callbacks.
        for (int block = 0; block < 200 && (block < 8 || (c.activePlayback && ! active)); ++block)
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < frames; ++i) buffer.setSample (ch, i, 0.125f);
            processor.processBlock (buffer, midi);
            std::this_thread::sleep_for (std::chrono::milliseconds (10));
            active = processor.activelyProcessingPlayback();
            host.engine += frames; if (c.playing) host.position += frames;
            clock.advanceBlock (frames, 48000);
        }
        require (processor.hostTransportReport() == c.report, c.why);
        require (processor.hasFreshHostStopForMaximumPeak() == c.provenStop, c.why);
        require (active == c.activePlayback, c.why);
        processor.setPlayHead (nullptr); processor.releaseResources();
    }
    std::cout << "VST3 prefetch (PRE and POST): playback reported, stop unproven, offline/no-context unreported PASS\n";
}
