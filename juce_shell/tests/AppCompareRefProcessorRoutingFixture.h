// Internal implementation fragment: included at the original scope.
#if defined (__APPLE__) || defined (_WIN32)
extern "C" inline std::uint64_t appHostClockNanos() noexcept
{
    return live_compare::callbackWallNanos();
}

template <typename Sample>
inline void verifyAppDawReturn (ProductTestClock& clock, juce::AudioProcessor::WrapperType wrapper,
                                std::uint32_t rate, bool idleOnly = false, bool reprepare = false)
{
    using namespace app_compare;
    using Report = KirinHyphaProcessorBase::HostTransportReport;
    using Action = PostAppAction;
    using Result = PostAppRequestResult;
    struct Host final : juce::AudioPlayHead
    {
        Report report = Report::absent;
        bool vst3 = false;
        bool recording = false;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setTimeInSamples (0);
            if (vst3 || report != Report::absent) p.setIsPlaying (report != Report::stopped);
           #if KIRIN_HYPHA_AU_CLOCK_PROVENANCE
            p.setKirinAuUsesHostTransportTimeline (report != Report::absent);
           #endif
            p.setIsRecording (recording);
           #if KIRIN_HYPHA_PRESENTATION_CLOCK
            p.setKirinVst3StopContextPresent (report != Report::absent); p.setKirinVst3TransportContextPresent (report != Report::absent);
            p.setKirinAaxStoppedSelectionReported (report == Report::stopped);
           #endif
            return p;
        }
    } host;
    struct Port final : PostHelperProcessorPort
    {
        PostHelperRefCommands owner;
        std::uint64_t next = epoch;
        bool authenticatedProduct() const noexcept override { return true; }
        Result request (Action a) noexcept override
        {
            const auto candidate = a == Action::choose ? next++ : next - 1;
            return owner.request (a, candidate, PostHelperBundleAdmission::verified).result;
        }
        PostAppSnapshot snapshot() const noexcept override
        {
            auto v = owner.snapshot (true, true, epoch);
            if (owner.listening()) v.matchPercent = 100;
            return v;
        }
    };
    for (auto report : {Report::absent, Report::stopped, Report::playing})
    {
        host.report = report;
        host.vst3 = wrapper == juce::AudioProcessor::wrapperType_VST3;
        juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
        auto processor = std::make_unique<KirinHyphaProcessorBase> (KirinHyphaProcessorBase::Role::Post);
        auto& post = *processor;
        auto layout = post.getBusesLayout();
        layout.inputBuses.set (0, juce::AudioChannelSet::stereo()); layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
        if (! post.setBusesLayout (layout)) throw std::runtime_error ("APP return stereo layout");
        post.setProcessingPrecision (sizeof (Sample) == sizeof (double)
            ? juce::AudioProcessor::doublePrecision : juce::AudioProcessor::singlePrecision);
        post.setPlayHead (&host);
        prepareFixtureProcessor (post, rate, frames);
        if (idleOnly && ! LiveTimingFixtureAccess::bindW5Clock (post, appHostClockNanos))
            throw std::runtime_error ("APP heartbeat clock binding");
        post.setMeterContextPreference (meter_context::MeterContext::twoMix, false);
        auto& route = *post.appRefTrialEndpoint();
        auto packetId = identity;
        if (! arm (route, clock.nanos(), rate, LiveTimingFixtureAccess::appFacts (post).hostFormatGeneration)) throw std::runtime_error ("APP return arm");
        auto port = std::make_unique<Port>();
        auto& owner = port->owner;
        using Control = PostHelperLifecycle;
        using Event = Control::Event;
        port->request (Action::choose);
        owner.observe (epoch, Event::helloVerified);
        const PostHelperRefCommands::SourceEvidence source {33, 7, 1, true, true};
        owner.observeChoice (epoch, source);
        port->request (Action::start);
        owner.observeCaptureReady (epoch, source, PostHelperRefCommands::CaptureAdmission::userPermitted, true);
        owner.observeAudioOutput (epoch, true);
        if (! owner.listening()) throw std::runtime_error ("APP return control setup");
        LiveTimingFixtureAccess::appPort (post, std::move (port));
        route.select (true);
        if (idleOnly)
        {
            using namespace std::chrono_literals;
            juce::AudioBuffer<Sample> last (2, frames);
            juce::MidiBuffer events;
            for (int n = 0; n < 9 && (n == 0 || last.getSample (0, 0) == Sample {}); ++n) // the App is 5 ms late
            {
                last.clear();
                if (! pushSized (route, n + 1, n * frames, clock.nanos(), frames, 0x3e800000u, 0xbf000000u,
                                 false, false, false, rate))
                    throw std::runtime_error ("APP inactive final packet");
                post.processBlock (last, events);
            }
            if (last.getSample (0, 0) == Sample {} || post.hostTransportReport() != report
                || ! LiveTimingFixtureAccess::w5HeartbeatLive (post))
                throw std::runtime_error ("APP inactive test requires an audible final block and live heartbeat");
            // No processor or editor callback between the press and the next observation.
            if (post.requestPostAppAction (Action::listenA) != Result::accepted)
                throw std::runtime_error ("APP inactive DAW request");
            clock.advance (2s);
            const auto view = post.postAppSnapshot();
            if (view.hostLive) throw std::runtime_error ("APP heartbeat did not expire");
            if (view.aOutputConfirmed || appSideOffer (view) != Action::listenApp
                || post.requestPostAppAction (Action::listenApp) != Result::accepted)
                throw std::runtime_error ("APP inactive DAW wait restarted when editor reopened");
            if (post.requestPostAppAction (Action::stop) != Result::accepted)
                throw std::runtime_error ("APP inactive END request");
            clock.advance (1999ms);
            if (! post.postAppSnapshot().localDawOutputPending)
                throw std::runtime_error ("APP new request reused an idle dismissal");
            clock.advance (1ms);
            if (LiveTimingFixtureAccess::appFacts (post).idleDismissal)
                throw std::runtime_error ("APP inactive END ignored an armed endpoint");
            route.stop();
            owner.observe (epoch, Event::quiescent);
            const auto facts = LiveTimingFixtureAccess::appFacts (post);
            owner.observeReturnProof (facts.aEpoch, facts.aCallback, facts.hostCallback, facts.hostLive, facts.idleDismissal);
            const auto ended = post.postAppSnapshot();
            if (facts.aEpoch || facts.aCallback || facts.idleDismissal != epoch || ended.aOutputConfirmed
                || appSideOffer (ended) != Action::choose || post.requestPostAppAction (Action::choose) != Result::accepted)
                throw std::runtime_error ("APP idle END must reopen selection without claiming ordinary A");
            post.releaseResources(); post.setPlayHead (nullptr);
            continue;
        }
        juce::AudioBuffer<Sample> audio (2, frames); juce::MidiBuffer midi;
        std::uint64_t seq = 1;
        #include "AppCompareNativeDeadlineFixture.h"
        // "ramp": blocks a selection change may take (5 ms delay + 5 ms crossfade) before the exact sound.
        const auto block = [&] (bool app, bool silence = false, int ramp = 0) { for (bool same = false; ! same; --ramp)
        {
            same = true;
            if (route.armed() && ! pushSized (route, seq, (seq - 1) * frames, clock.nanos(), frames,
                                             silence ? 0u : 0x3e800000u, silence ? 0u : 0xbf000000u,
                                             false, false, false, rate, packetId))
                throw std::runtime_error ("APP return packet");
            ++seq;
            const Sample original[] { Sample (-0.), Sample (.12500000000000006) };
            for (int ch : {0, 1}) std::fill_n (audio.getWritePointer (ch), frames, original[ch]);
            post.processBlock (audio, midi);
            clock.advanceBlock (frames, rate);
            if (post.hostTransportReport() != report || post.getLatencySamples() != 0)
                throw std::runtime_error ("APP return host context");
            for (int ch : {0, 1})
            {
                const Sample expected = silence ? Sample (0.) : app ? Sample ((ch ? -.5f : .25f) * static_cast<float> (std::pow (10., -.3)))
                                            : original[ch];
                for (int i = 0; i < frames; ++i)
                    if (std::memcmp (&expected, audio.getReadPointer (ch) + i, sizeof (Sample)))
                        if (same = false; ramp <= 0) throw std::runtime_error ("APP return output wrapper=" + std::to_string (int (wrapper))
                            + " rate=" + std::to_string (rate) + " bits=" + std::to_string (sizeof (Sample) * 8)
                            + " transport=" + std::to_string (int (report)) + " block=" + std::to_string (seq - 1)
                            + " channel=" + std::to_string (ch) + " frame=" + std::to_string (i)
                            + " wanted=" + std::to_string (expected) + " got=" + std::to_string (audio.getSample (ch, i)));
            }
        } };
        const auto offer = [&] { return appSideOffer (post.postAppSnapshot()); };
        if (! reprepare)
        {
            #include "AppCompareProcessorGapFixture.h"
            LiveTimingFixtureAccess::pendingAppReturn (post, epoch);
            block (true, true, 9); // silence written by APP is still a replacement
            if (LiveTimingFixtureAccess::appFacts (post).aEpoch || ! post.postAppSnapshot().localDawOutputPending)
                throw std::runtime_error ("silent APP overwrite confirmed the DAW route");
            block (true, false, 9);
            if (LiveTimingFixtureAccess::appFacts (post).aEpoch || ! post.postAppSnapshot().localDawOutputPending)
                throw std::runtime_error ("APP audio confirmed the DAW route");
        }
        else block (true, false, 9);
        if (reprepare)
        {
            const auto facts = [&] { return LiveTimingFixtureAccess::appFacts (post); };
            auto generation = facts().hostFormatGeneration;
            const auto prepare = [&] (double delta = 0.)
            {
                post.prepareToPlay (rate + delta, frames);
                const auto after = facts();
                if (! generation || generation == after.hostFormatGeneration || after.hostRateHz != rate
                    || after.aEpoch || after.aCallback) throw std::runtime_error ("APP preparation boundary");
                generation = after.hostFormatGeneration;
            };
            if (! post.postAppSnapshot().hearingApp || post.postAppSnapshot().appOutputUnconfirmed)
                throw std::runtime_error ("APP active before prepare");
            prepare();
            if (route.observedOutputEpoch()) throw std::runtime_error ("worker retained APP receipt across prepare");
            const auto changed = post.postAppSnapshot();
            if (changed.hearingApp || ! changed.appOutputUnconfirmed || changed.appFrameReceived)
                throw std::runtime_error ("previous native APP receipt survived reuse");
            block (false); // worker has not seen the new generation yet
            if (post.requestPostAppAction (Action::listenA) != Result::accepted)
                throw std::runtime_error ("DAW after prepare");
            block (false);
            if (post.postAppSnapshot().localDawOutputPending) throw std::runtime_error ("new DAW receipt");
            prepare (-0.0005);
            if (! post.postAppSnapshot().localDawOutputPending) throw std::runtime_error ("old DAW receipt");
            block (false);
            if (post.postAppSnapshot().localDawOutputPending) throw std::runtime_error ("DAW receipt renewal");
            LiveTimingFixtureAccess::pendingAppReturn (post, epoch);
            route.stop();
            block (false);
            if (facts().aEpoch != epoch) throw std::runtime_error ("A receipt before prepare");
            prepare();
            block (false);
            if (facts().aEpoch != epoch) throw std::runtime_error ("A receipt renewal");
            ++packetId.generation;
            seq = 1;
            if (! arm (route, clock.nanos(), rate, generation, packetId)
                || post.requestPostAppAction (Action::listenApp) != Result::accepted)
                throw std::runtime_error ("APP rearm on current format");
            route.select (true);
            block (true, false, 9);
            if (! post.postAppSnapshot().hearingApp || post.postAppSnapshot().appOutputUnconfirmed)
                throw std::runtime_error ("APP native receipt after rearm");
            if (rate == 44100 && report == Report::playing)
            {
                post.prepareToPlay (47999.9995, frames);
                const auto fractional = facts();
                post.prepareToPlay (48000., frames);
                const auto reused = facts();
                if (fractional.hostRateHz != unsupportedHostRateHz || reused.hostRateHz != unsupportedHostRateHz
                    || ! fractional.hostFormatGeneration || fractional.hostFormatGeneration == reused.hostFormatGeneration
                    || reused.aEpoch || reused.currentCallback() || route.observedOutputEpoch())
                    throw std::runtime_error ("fractional prepared rate was rounded on reuse");
            }
            post.releaseResources(); post.setPlayHead (nullptr);
            continue;
        }
        if (post.requestPostAppAction (Action::listenA) != Result::accepted || offer())
            throw std::runtime_error ("APP DAW request reused an earlier callback");
        post.processBlockBypassed (audio, midi);
        if (offer()) throw std::runtime_error ("bypass confirmed DAW");
        host.recording = true; block (false); host.recording = false;
        post.setNonRealtime (true); block (false); post.setNonRealtime (false);
        if (offer()) throw std::runtime_error ("record or offline confirmed DAW");
        block (false);
        post.processBlockBypassed (audio, midi);
        if (offer() != Action::listenApp || post.requestPostAppAction (*offer()) != Result::accepted)
            throw std::runtime_error ("APP not selectable after DAW");
        block (true, false, 9);
        if (post.requestPostAppAction (Action::stop) != Result::accepted || offer())
            throw std::runtime_error ("APP END reused local DAW evidence");
        block (false, false, 9);
        block (false); // END: another whole native block, even before retiring the endpoint
        if (LiveTimingFixtureAccess::appFacts (post).aEpoch) throw std::runtime_error ("armed END proof");
        route.stop();
        owner.observe (epoch, Event::quiescent);
        block (false);
        post.setNonRealtime (true); block (false); post.setNonRealtime (false);
        const auto facts = LiveTimingFixtureAccess::appFacts (post);
        owner.observeReturnProof (facts.aEpoch, facts.aCallback, facts.hostCallback, facts.hostLive);
        if (facts.aEpoch != epoch || facts.aCallback >= facts.hostCallback || offer() != Action::choose)
            throw std::runtime_error ("APP END did not retain the actual unity callback");
        PostAppSnapshot next;
        next.generation = epoch + 1;
        next.phase = PostAppSnapshot::Phase::choosing;
        if (! LiveTimingFixtureAccess::refreshAppReturn (post, {})
            || ! LiveTimingFixtureAccess::refreshAppReturn (post, next))
            throw std::runtime_error ("opening a new picker discarded DAW proof");
        next.selectedPid = 99;
        next.phase = PostAppSnapshot::Phase::ready;
        if (LiveTimingFixtureAccess::refreshAppReturn (post, next) || LiveTimingFixtureAccess::appFacts (post).aEpoch)
            throw std::runtime_error ("confirmed replacement retained an older DAW request");
        if (post.requestPostAppAction (Action::choose) != Result::accepted
            || post.postAppSnapshot().phase != PostAppSnapshot::Phase::opening
            || post.postAppSnapshot().generation != epoch + 1)
            throw std::runtime_error ("APP picker did not reopen after END");
        post.releaseResources();
        post.setPlayHead (nullptr);
    }
}
#endif
inline void verifyProcessor (bool contendOwnership = false)
{
    ProductTestClock clock;
    if (! contendOwnership) verifyInterruptedMatch();
    if (! contendOwnership) verifyReplacementNotice();
   #if defined (__APPLE__) || defined (_WIN32)
    if (! contendOwnership)
        for (auto wrapper : {juce::AudioProcessor::wrapperType_VST3, juce::AudioProcessor::wrapperType_AudioUnit,
                             juce::AudioProcessor::wrapperType_AAX})
            for (auto rate : {44100u, 48000u})
            {
                verifyAppDawReturn<float> (clock, wrapper, rate);
                verifyAppDawReturn<double> (clock, wrapper, rate);
                verifyAppDawReturn<float> (clock, wrapper, rate, false, true);
                verifyAppDawReturn<double> (clock, wrapper, rate, false, true);
            }
    if (! contendOwnership)
        verifyAppDawReturn<float> (clock, juce::AudioProcessor::wrapperType_VST3, 44100, true);
   #endif
    struct Host final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p; p.setIsPlaying (playing); p.setIsRecording (recording);
            p.setTimeInSamples (position);
            return p;
        }
        bool playing = true, recording = false;
        std::int64_t position = 0;
    } host;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    KirinHyphaProcessorBase post (KirinHyphaProcessorBase::Role::Post);
    auto layout = post.getBusesLayout();
    layout.inputBuses.set (0, juce::AudioChannelSet::stereo()); layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
    if (! post.setBusesLayout (layout)) throw std::runtime_error ("REF APP stereo fixture");
    post.setPlayHead (&host);
    prepareFixtureProcessor (post, 48000, frames);
    if (contendOwnership && ! post.prepareAppTrialOwnershipFixture())
        throw std::runtime_error ("APP test requires the actual initialized Reference controller");
    auto* route = post.appRefTrialEndpoint();
    if (! route || ! arm (*route, clock.nanos(), 48000, LiveTimingFixtureAccess::appFacts (post).hostFormatGeneration)) throw std::runtime_error ("REF APP arm");
    if (! contendOwnership) renderAppComparisonStates();

    juce::AudioBuffer<float> audio (2, frames); juce::MidiBuffer midi;
    std::uint64_t sequence = 1;
    const auto go = [&] (bool expectE, int ramp = 0) { for (bool same = false; ! same; --ramp) // see block() above
    {
        same = true;
        if (! push (*route, sequence++, clock.nanos())) throw std::runtime_error ("REF APP transport");
        std::array<float, frames> a[2];
        a[0].fill (-0.0f); a[1].fill (0.125f);
        for (int c = 0; c < 2; ++c)
            std::memcpy (audio.getWritePointer (c), a[c].data(), frames * sizeof(float));
        post.processBlock (audio, midi);
        for (int c = 0; c < 2; ++c)
        {
            if (expectE)
            {
                const float scalar = static_cast<float> (std::pow (10.0, -0.3));
                const float expected = (c == 0 ? 0.25f : -0.5f) * scalar;
                for (int i = 0; i < frames; ++i)
                    if (audio.getSample (c, i) != expected)
                        if (same = false; ramp <= 0) throw std::runtime_error ("no matched E at REF output");
            }
            else if (std::memcmp (audio.getReadPointer (c), a[c].data(), frames * sizeof(float)) != 0)
                if (same = false; ramp <= 0) throw std::runtime_error ("APP guard changed A bits");
        }
        host.position += frames;
        clock.advanceBlock (frames, 48000);
    } };
    go (false);
    if (contendOwnership)
    {
        using namespace std::chrono_literals;
        std::promise<void> entered, finished;
        auto enteredFuture = entered.get_future();
        auto finishedFuture = finished.get_future();
        std::atomic<bool> finishedWithOwnershipHeld { false };
        std::thread control ([&]
        {
            if (! post.withAppTrialOwnershipLocks ([&]
                {
                    entered.set_value();
                    finishedWithOwnershipHeld.store (finishedFuture.wait_for (30s) == std::future_status::ready);
                }))
                entered.set_exception (std::make_exception_ptr (
                    std::runtime_error ("APP test could not hold all three actual ownership locks")));
        });
        std::exception_ptr error;
        try
        {
            if (enteredFuture.wait_for (60s) != std::future_status::ready)
                throw std::runtime_error ("APP control barrier not established");
            enteredFuture.get(); // Propagate a missing real setup before testing any samples.
            go (false); // Receiver armed; deselected must keep A bit-identical.
            route->select (true);
            go (true, 9); // Same callback still plays matched E with all three locks held.
            route->select (false);
        }
        catch (...) { error = std::current_exception(); }
        finished.set_value();
        control.join();
        if (error) std::rethrow_exception (error);
        if (! finishedWithOwnershipHeld.load())
            throw std::runtime_error ("APP processBlock waited on an ownership lock");
    }
    route->select (true); go (true, 9);
    host.recording = true; go (false); host.recording = false;
    post.setNonRealtime (true); go (false); post.setNonRealtime (false);
    host.playing = false;
    go (true, 9); // stopped transport, but a live real-time processBlock
    route->select (false); go (false, 9);
    route->select (true); go (true, 9); // same matched scalar, no second measurement
    host.recording = true; go (false); host.recording = false;
    post.setNonRealtime (true); go (false); post.setNonRealtime (false);
    route->confirmListening();
    post.setMeterContextPreference (meter_context::MeterContext::trackStem, false);
    go (false);
    post.setMeterContextPreference (meter_context::MeterContext::twoMix, false);
    go (false);
    if (route->mustRestartMatch() || route->matchPercent() != 100)
        throw std::runtime_error ("APP discarded completed match on TRACK");
    route->select (false); route->acknowledgeTrackReturn();
    route->chooseApp (true); route->select (true); go (true, 9);
    host.playing = true;
    juce::MemoryBlock saved;
    post.getStateInformation (saved);
    go (true); // saving alone never ends the user's selection
    post.processBlockBypassed (audio, midi);
    if (route->observedOutputEpoch() || post.hasLiveInput()
        || post.hostTransportReport() != KirinHyphaProcessorBase::HostTransportReport::absent
        || post.signalStateLive() != KIRIN_SIGNAL_STATE_BYPASSED)
        throw std::runtime_error ("direct bypass kept APP or meter evidence");
    go (true, 9);
    post.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    LiveTimingFixtureAccess::serviceTiming (post);
    if (route->wantsApp() || route->observedOutputEpoch())
        throw std::runtime_error ("same-context state restore retained APP intent");
    go (false, 9);
    route->select (false); go (false, 9);
    if (post.getLatencySamples() != 0) throw std::runtime_error ("REF APP added latency");
    post.releaseResources();
    if (route->armed()) throw std::runtime_error ("REF APP survived releaseResources");
    post.setPlayHead (nullptr);
}
inline void verifyReturnInterleave()
{
    ProductTestClock clock;
    struct Host final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p; p.setIsPlaying (true); p.setTimeInSamples (sample); return p;
        }
        std::int64_t sample = 0;
    } host;
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    KirinHyphaProcessorBase post (KirinHyphaProcessorBase::Role::Post);
    auto layout = post.getBusesLayout();
    layout.inputBuses.set (0, juce::AudioChannelSet::stereo()); layout.outputBuses.set (0, juce::AudioChannelSet::stereo());
    if (! post.setBusesLayout (layout)) throw std::runtime_error ("APP RETURN stereo fixture");
    post.setPlayHead (&host);
    prepareFixtureProcessor (post, 48000, frames);
    if (! post.prepareAppTrialOwnershipFixture()) throw std::runtime_error ("APP RETURN actual Reference controller");
    auto* route = post.appRefTrialEndpoint();
    if (! route || ! arm (*route, clock.nanos(), 48000, LiveTimingFixtureAccess::appFacts (post).hostFormatGeneration)) throw std::runtime_error ("APP RETURN arm");
    route->select (true);
    juce::AudioBuffer<float> audio (2, frames); juce::MidiBuffer midi;
    std::uint64_t sequence = 1;
    constexpr float a = 0.625f;
    const auto go = [&]
    {
        if (! push (*route, sequence++, clock.nanos())) throw std::runtime_error ("APP RETURN transport");
        for (int c = 0; c < 2; ++c) std::fill_n (audio.getWritePointer (c), frames, a);
        post.processBlock (audio, midi);
        host.sample += frames; clock.advanceBlock (frames, 48000);
    };
    const auto gain = static_cast<float> (std::pow (10.0, -6.0 * 0.05));
    for (int i = 0; i < 9; ++i) go(); // the App is 5 ms late and fades in over 5 ms
    if (audio.getSample (0, 0) != 0.25f * gain)
        throw std::runtime_error ("APP RETURN positive control: APP did not play");
    post.appTrialHoldA(); // no selected Reference role; only the held A attenuation
    for (int i = 0; i < 32; ++i) go();
    const auto expectAttenuatedA = [&]
    {
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < frames; ++i)
                if (std::abs (audio.getSample (c, i) - a * gain) > 1.0e-6f)
                    throw std::runtime_error ("APP replaced attenuated A at the RETURN interleave");
    };
    expectAttenuatedA();
    post.appTrialScheduleReturnInterleave();
    go();
    expectAttenuatedA();
    post.releaseResources();
    post.setPlayHead (nullptr);
}
