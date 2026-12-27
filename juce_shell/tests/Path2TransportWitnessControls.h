#pragma once
#include "TestProcessorStorage.h"
#include <array>
#include <cstdint>
#include <iostream>
#include <memory>

namespace hypha::tests
{
// Inject only the wrapper inputs. Host names label planned real runs; this
// is not a renderer, proprietary host simulation, or scored EBU evidence.
template <typename Require>
void verifyPath2TransportWitnessControls (Require require)
{
   #if KIRIN_HYPHA_PRESENTATION_CLOCK && KIRIN_HYPHA_AU_CLOCK_PROVENANCE
    using Processor = KirinHyphaProcessorBase;
    using AP = juce::AudioProcessor;
    struct Host final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setTimeInSamples (position);
            if (report) p.setIsPlaying (playing);
            p.setIsRecording (false);
            p.setKirinVst3StopContextPresent (affirmative); p.setKirinVst3TransportContextPresent (affirmative);
            p.setKirinAaxStoppedSelectionReported (affirmative && ! playing);
            p.setKirinAuUsesHostTransportTimeline (affirmative);
            return p;
        }
        std::int64_t position = 0;
        bool report = true, playing = true, affirmative = true;
    };
    struct Route { const char* name; AP::WrapperType format; };
    for (const auto route : std::array<Route, 6> {{
        {"Logic/AU", AP::wrapperType_AudioUnit}, {"REAPER/VST3", AP::wrapperType_VST3},
        {"Cubase/VST3", AP::wrapperType_VST3}, {"Pro Tools/AAX", AP::wrapperType_AAX},
        {"Studio Pro/VST3", AP::wrapperType_VST3}, {"Cakewalk/VST3", AP::wrapperType_VST3}
    }})
    {
        Host host;
        AP::setTypeOfNextNewPlugin (route.format);
        auto post = std::make_unique<Processor> (Processor::Role::Post);
        auto layout = post->getBusesLayout();
        layout.inputBuses.set (0, juce::AudioChannelSet::stereo());
        layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
        require (post->setBusesLayout (layout), "Path2 witness fixture negotiates stereo");
        post->setPlayHead (&host);
        prepareFixtureProcessor (*post, 48000, 480);
        juce::AudioBuffer<float> audio (2, 480);
        juce::MidiBuffer midi;
        const auto feed = [&] { audio.clear(); post->processBlock (audio, midi); };
        using Report = Processor::HostTransportReport;
        feed();
        require (post->hostTransportReport() == Report::playing && ! post->hasFreshHostStopForMaximumPeak(),
                 "Path2 playing block (then no more callbacks) is not a Stop");
        host.position += 480;
        host.playing = false;
        host.report = false;
        host.affirmative = false;
        require (! post->hasFreshHostStopForMaximumPeak(), "Changing an unsampled transport cannot create a Stop");
        feed();
        require (! post->hasFreshHostStopForMaximumPeak(), "Unproven false/clock must not admit exact MAX TP");
        if (route.format != AP::wrapperType_VST3)
            require (post->hostTransportReport() == Report::absent, "Missing AU/AAX report is not stopped");
        host.report = true;
        host.affirmative = true;
        feed();
        require (post->hostTransportReport() == Report::stopped && post->hasFreshHostStopForMaximumPeak(),
                 "Current stopped project callback admits the ordinary witness");
        post->setNonRealtime (true);
        feed();
        require (! post->hasFreshHostStopForMaximumPeak(), "Offline callback does not preserve an old witness");
        post->setNonRealtime (false);
        host.playing = true;
        host.position += 480;
        feed();
        require (post->hostTransportReport() == Report::playing && ! post->hasFreshHostStopForMaximumPeak(),
                 "Resume clears the stopped witness before a new block may count");
        post->setPlayHead (nullptr);
        post->releaseResources();
        std::cout << "PATH2_SIMULATED_STOP_WITNESS\t" << route.name << '\n';
    }
   #else
    (void) require; // This build does not include the corresponding wrapper inputs.
   #endif
}
}
