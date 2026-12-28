// Inside verifyAppDawReturn, both precisions and all wrappers. Withhold packets, never callbacks.
// The tail contains only the preceding APP signal. The two DAW channels have the opposite signs.
block (true, false, 9);
if (! presentsAudibleApp (post.postAppSnapshot())) throw std::runtime_error ("APP before dropout");
const auto gap = [&] (int n)
{
    for (int i = 0; i < frames; ++i)
    {
        audio.setSample (0, i, Sample (-.125));
        audio.setSample (1, i, Sample (.12500000000000006));
        if constexpr (std::is_same_v<Sample, double>)
            if (n >= 4 && (i & 1)) audio.setSample (1, i, 1.e-60); // projects to float zero
    }
    post.processBlock (audio, midi);
    clock.advanceBlock (frames, rate);
    if (route.observedOutputEpoch() || ! route.outputSilenced() || ! route.wantsApp())
        throw std::runtime_error ("APP missing block claimed a receipt or lost selection");
    for (int i = 0; i < frames; ++i)
        if (! gapTail (audio.getSample (0, i), audio.getSample (1, i), n * frames + i, rate))
            throw std::runtime_error ("DAW leaked during APP dropout");
};
gap (0);
if (! presentsAudibleApp (post.postAppSnapshot())) throw std::runtime_error ("one lost block changed APP status");
block (true, false, 9);
if (! presentsAudibleApp (post.postAppSnapshot())) throw std::runtime_error ("APP failed to resume");
for (int n = 0; n < 6; ++n) gap (n);
if (post.requestPostAppAction (Action::listenA) != Result::accepted)
    throw std::runtime_error ("DAW unavailable in APP silence");
block (false, false, 4);
block (false); // memcmp includes negative zero and the low bits of the double input
if (post.requestPostAppAction (Action::listenApp) != Result::accepted)
    throw std::runtime_error ("APP after DAW in gap");
block (true, false, 9);
route.confirmListening();
post.setMeterContextPreference (meter_context::MeterContext::trackStem, false);
block (false); // TRACK returns the original bits immediately
post.setMeterContextPreference (meter_context::MeterContext::twoMix, false);
block (false);
if (! route.pendingTrackReturn() || route.wantsApp() || route.matchPercent() != 100)
    throw std::runtime_error ("TRACK lost the match or resumed APP");
route.acknowledgeTrackReturn();
route.chooseApp (true);
route.select (true);
block (true, false, 9);
