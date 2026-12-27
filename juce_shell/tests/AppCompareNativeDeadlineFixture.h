// Inside verifyAppDawReturn: expire the lease between the float projection and the final native write.
if constexpr (std::is_same_v<Sample, double>)
{
    if (!reprepare)
    {
        const auto generation = LiveTimingFixtureAccess::appFacts (post).hostFormatGeneration;
        for (bool heard : {false,true}) for (bool silent : {false,true})
        {
            ++packetId.generation;
            if (!route.armQuiescent ({packetId,rate,1,stereo,200000000,true},epoch,false,generation)
                || !state (route,wire::State::audioValid,clock.nanos(),packetId)) throw std::runtime_error ("deadline arm");
            route.publishMatch (planMatch ({-23,-12,100,100,epoch},{-17,-6,100,100,epoch},epoch));
            route.select (true);
            const double input = .12500000000000006;
            std::uint64_t packets = 0;
            const auto feed = [&] {
                if (!pushSized (route,packets+1,packets*frames,clock.nanos(),frames,silent ? 0u : 0x3e800000u,0,false,false,false,rate,packetId))
                    throw std::runtime_error ("deadline packet");
                ++packets;
                for (int ch : {0,1}) std::fill_n (audio.getWritePointer (ch),frames,input);
            };
            // Past the delay line and the crossfade: the App is what is heard.
            for (int played = 0; heard && played < 4096; played += frames)
            {
                feed(); post.processBlock (audio,midi); clock.advanceBlock (frames,rate);
                if (!route.observedOutputEpoch()) throw std::runtime_error ("deadline App did not play");
            }
            feed();
            clock.advance (std::chrono::nanoseconds (199799999));
            testAppWriteDelay = 400000;
            post.processBlock (audio,midi);
            if (testAppWriteDelay || route.observedOutputEpoch()) throw std::runtime_error ("native deadline witness");
            // Until the App has sounded the DAW goes on, bit for bit. After that a late block is silence, never the DAW.
            for (int ch : {0,1}) for (int i=0;i<frames;++i)
                if (audio.getSample (ch, i) != (heard ? 0. : input))
                    throw std::runtime_error (heard ? "late APP leaked DAW into double output" : "late first APP block touched the DAW");
        }
        ++packetId.generation;
        if (!arm (route,clock.nanos(),rate,generation,packetId)) throw std::runtime_error ("deadline rearm");
        route.select (true);
    }
}
