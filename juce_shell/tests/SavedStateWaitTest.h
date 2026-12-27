#pragma once

// Included by live_compare_publication_product_test.cpp, inside its anonymous namespace.
// Logic on Apple silicon prepares a plug-in that is not on screen and hands it the project's state seconds later.
void savedStateArrivesLate()
{
    using hypha::saved_state_wait::over;
    static_assert (over ({ false, 0.0, -1.0, false }) && ! over ({ true, 9000.0, -1.0, true }));
    static_assert (over ({ true, 10000.0, -1.0, true }) && ! over ({ true, 119000.0, -1.0, false }));
    static_assert (over ({ true, 120000.0, -1.0, false }) && over ({ true, 4000.0, 4000.0, false }));
    static_assert (! over ({ true, 60000.0, 3900.0, false }) && over ({ true, 1500.0, 1500.0, true }));
    Clock clock;
    const juce::String saved ("0a5ab104-8371-4c06-a689-eb0c6018e53e");
    const auto fresh = [&] (juce::AudioProcessor::WrapperType format, bool isolated)
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (format);
        auto processor = std::make_unique<Processor> (Processor::Role::Pre);
        processor->setPlayHead (&clock);
        processor->prepareToPlay (48000, frames);
        LiveTimingFixtureAccess::isolatedAudioUnit (*processor, isolated);
        for (int tick = 0; tick < 14; ++tick) LiveTimingFixtureAccess::serviceProcessorTimer (*processor);
        return processor;
    };
    // Anywhere else the grace period of ten ticks is all there is.
    require (fresh (juce::AudioProcessor::wrapperType_VST3, true)->instanceId().isNotEmpty(), "a VST3 begins after its grace period");
   #if JUCE_MAC
    require (fresh (juce::AudioProcessor::wrapperType_AudioUnit, false)->instanceId().isNotEmpty(),
             "an Audio Unit inside its DAW begins after its grace period");
    {
        auto pre = fresh (juce::AudioProcessor::wrapperType_AudioUnit, true);
        require (pre->instanceId().isEmpty() && ! hypha::tests::fixtureStorageReady (*pre), "no ID of its own while the state is on its way");
        {
            const auto reading = LiveTimingFixtureAccess::midRestore (*pre);
            for (int tick = 0; tick < 3; ++tick) LiveTimingFixtureAccess::serviceProcessorTimer (*pre);
            require (pre->instanceId().isEmpty(), "nothing begins while the state is being read");
        }
        juce::XmlElement xml ("KirinHyphaState");
        xml.setAttribute ("instance_id", saved);
        juce::MemoryBlock state;
        juce::AudioProcessor::copyXmlToBinary (xml, state);
        pre->setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        LiveTimingFixtureAccess::serviceProcessorTimer (*pre);
        require (pre->instanceId() == saved && hypha::tests::fixtureStorageReady (*pre), "the late state opens the saved instance");
        pre->prepareToPlay (96000, frames); // a rebuild keeps the ID it has and does not wait again
        for (int tick = 0; tick < 3; ++tick) LiveTimingFixtureAccess::serviceProcessorTimer (*pre);
        require (pre->instanceId() == saved && hypha::tests::fixtureStorageReady (*pre), "a new format is not held back");
    }
    {
        auto pre = fresh (juce::AudioProcessor::wrapperType_AudioUnit, true);
        require (pre->instanceId().isEmpty(), "a new insert waits while it has no window");
        LiveTimingFixtureAccess::savedStateWaited (*pre, 121000.0);
        LiveTimingFixtureAccess::serviceProcessorTimer (*pre);
        require (pre->instanceId().isNotEmpty() && hypha::tests::fixtureStorageReady (*pre), "the wait ends without a state");
        const auto own = pre->instanceId();
        pre->prepareToPlay (96000, frames);
        for (int tick = 0; tick < 14; ++tick) LiveTimingFixtureAccess::serviceProcessorTimer (*pre);
        require (pre->instanceId() == own && hypha::tests::fixtureStorageReady (*pre), "an ID of its own does not wait again");
    }
   #endif
}
