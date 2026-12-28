#pragma once
// Included after PostReturnPcmCases.h, in its namespace. A chain that does not
// give a channel back: the take ends soon and says which channel, POST stays
// muted, and one press of the mute notice returns the output.
inline void verifyMissingReturn (hypha::signal_product::EndpointIdentity id, unsigned silent, const char* project)
{
    using namespace hypha::signal_product;
    using Action = hypha::signal_measure::NativeCallback::UserAction;
    NothingHeld before;
    StalledEndpoints pair (id, project);
    pair.through = true;
    pair.silentChannels = silent;
    pair.playUntilPressable();
    require (pair.wasReady && pair.press (1), "missing return: a real take starts");
    const auto action = pair.post.currentUserActionId();
    const auto from = pair.clock.nanos();
    for (int i = 0; i < 1200 && wait_cause::endBook.find (action) == wait_cause::Cause::none; ++i)
    {
        stoppedRealTime();
        pair.play (1);
    }
    const auto why = wait_cause::endBook.find (action);
    std::printf ("missing return %u: %s channels %u after %llu ms\n", silent, wait_cause::word (why),
                 unsigned (wait_cause::endBook.channels (action)),
                 static_cast<unsigned long long> ((pair.clock.nanos() - from) / 1000000ULL));
    require (why == wait_cause::Cause::signalNotReturned, "missing return: said to be the signal");
    require (wait_cause::endBook.channels (action) == silent, "missing return: the channel is named");
    require (pair.clock.nanos() - from < 10000000000ULL, "missing return: well before the take limit");
    pair.through = false;
    pair.postIn = 0.5f;
    // Ended early, and still muted: no second take starts over the mute.
    pair.play (300);
    require (pair.postOut == 0.0f && pair.post.ownsPostOutput(), "missing return: POST stays muted");
    (void) pair.press (2);
    pair.play (100);
    require (pair.preOut == 0.0f && pair.postOut == 0.0f, "missing return: no new take while muted");
    require (pair.post.userAction (Action::releaseQuietTail, 3), "missing return: the mute notice is accepted");
    for (int i = 0; i < 100 && pair.postOut != 0.5f; ++i) { stoppedRealTime(); pair.play (1); }
    require (pair.postOut == 0.5f, "missing return: one press returns the output");
}
inline void verifyMissingReturnCases (hypha::signal_product::EndpointIdentity id)
{
    const auto described = describedStopped (id, "Logic Pro", "AUHostVersion 0x000c0400", 1);
    verifyMissingReturn (described, 3u, "7f1c2a4e-aaaa-4c8e-9d2b-0a1b2c3d4e01");
    verifyMissingReturn (described, 2u, "7f1c2a4e-aaaa-4c8e-9d2b-0a1b2c3d4e02");
    verifyMissingReturn (described, 1u, "7f1c2a4e-aaaa-4c8e-9d2b-0a1b2c3d4e03");
}
