#pragma once
#include <algorithm>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>
// Included after StoppedStallCases.h, in its namespace. What a listener gets: the
// PCM that really leaves a POST after its mute, through the registry, the command,
// the process-wide hold and the 20 ms rise. The take itself is offered, started and
// recorded in the same precision and channels; the blocks of the return are the user's.

// A user starts with nothing held. The cases before this one leave takes whose POST went
// away in the middle, which mute every later POST of the process until somebody presses.
struct NothingHeld
{
    NothingHeld()
    {
        hypha::tests::ProductTestClock clock;
        hypha::signal_product::ProductEndpoint any;
        (void) any.userAction (hypha::signal_measure::NativeCallback::UserAction::releaseQuietTail, 3);
    }
};
template <typename Sample>
struct ReturningPost
{
    using Endpoint = hypha::signal_product::ProductEndpoint;
    using Action = hypha::signal_measure::NativeCallback::UserAction;
    static constexpr double level = 0.5; // the chain is loud all the time
    NothingHeld before; // first: PRE and POST of the pair are made after it
    StalledEndpoints pair;
    int frames { 1024 }; // of the take; `small` once it has stopped
    const int small;

    ReturningPost (const hypha::signal_product::EndpointIdentity& id, const char* project, int returning)
        : pair (id, project), small (returning)
    {
        require (id.host.precision == sizeof (Sample) * 8, "the take runs in the precision of its return");
        pair.through = true;
        pair.playUntilPressable();
        require (pair.wasReady && pair.press (1), "a real take starts");
        for (int i = 0; i < 600 && pair.preOut == 0.0f && ! pair.wasRevoked; ++i) { stoppedRealTime(); pair.play (1); }
        require (pair.preOut > 0.0f && pair.post.ownsPostOutput(), "the test signal plays and POST is muted");
    }
    // One callback of this POST: its input is `level` on every channel.
    std::vector<double> block (Endpoint& post, bool playing = false)
    {
        using namespace hypha;
        const int channels = pair.postId.host.channels;
        juce::AudioBuffer<Sample> pcm (channels, frames);
        for (int ch = 0; ch < channels; ++ch)
            juce::FloatVectorOperations::fill (pcm.getWritePointer (ch), static_cast<Sample> (level), frames);
        const auto& h = pair.postId.host;
        HostProcessClock at {};
        at.playing = playing;
        at.hasPosition = true; at.clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE; at.positionSamples = 4800;
        at.auxiliary = { pair.render, static_cast<AuxiliaryClockSource> (h.clockSource), true };
        post.process (pcm, at, pair.clock.nanos(), h.prepare, h.rate, h.wrapper, true, channels, playing ? 2 : 1,
                      false, false, false, false);
        std::vector<double> heard;
        for (int n = 0; n < frames; ++n)
        {
            require (pcm.getSample (0, n) == pcm.getSample (channels - 1, n), "both channels are treated alike");
            heard.push_back (static_cast<double> (pcm.getSample (0, n)));
        }
        return heard;
    }
    void next() { pair.clock.advanceBlock (frames, 48000); pair.render += frames; }
    static bool silent (const std::vector<double>& x)
    { return std::all_of (x.begin(), x.end(), [] (double v) { return v == 0.; }); }
    static bool untouched (const std::vector<double>& x)
    { return std::all_of (x.begin(), x.end(), [] (double v) { return v == level; }); }
    // From the block given, or from the next one: exactly zero first, never downwards, no
    // step larger than a 20 ms rise has, whole after it. Not called restored in the middle.
    bool rises (Endpoint& post, std::vector<double> x = {})
    {
        constexpr size_t length = 960; // 20 ms at 48 kHz
        if (x.empty()) x = block (post);
        while (x.size() < length + 1)
        {
            if (x.size() < length && post.postOutputReturned()) return false; // called restored too early
            next();
            for (const auto v : block (post)) x.push_back (v);
        }
        if (x[0] != 0. || x[length / 2] > 0.6 * level || x[length - 1] >= level) return false;
        for (size_t n = 1; n < x.size(); ++n)
            if (x[n] < x[n - 1] || x[n] - x[n - 1] > level * 0.002) return false;
        return std::all_of (x.begin() + length, x.end(), [] (double v) { return v == level; });
    }
    bool stop() { return pair.post.userAction (Action::stop, 2); }
    static bool release (Endpoint& post) { return post.userAction (Action::releaseQuietTail, 3); }
};

template <typename Sample>
void verifyPostReturnPcm (hypha::signal_product::EndpointIdentity id, int channels, int returning)
{
    id.host.precision = sizeof (Sample) * 8;
    id.host.channels = static_cast<std::uint8_t> (channels);
    using Post = ReturningPost<Sample>;
    {
        // The press after a stop: silent up to the press, then the very next block rises.
        Post at (id, "4f1c2a4e-aaaa-4c8e-9d2b-0a1b2c3d4e5f", returning);
        require (! Post::release (at.pair.post), "never while PRE may still sound");
        require (at.stop(), "stop accepted");
        for (int i = 0; i < 20; ++i) { require (Post::silent (at.block (at.pair.post)), "no sound after a stop"); at.next(); }
        at.frames = at.small;
        typename Post::Endpoint replacing;
        require (Post::silent (at.block (replacing)), "a POST made during the mute is muted too");
        require (Post::release (at.pair.post), "one press is accepted");
        require (at.rises (at.pair.post), "and the next block already rises from zero");
        require (! at.pair.post.ownsPostOutput(), "no command mutes it any more");
        require (at.rises (replacing), "nor the one that replaced it");
        at.next();
        require (Post::untouched (at.block (at.pair.post)), "then the input passes as it is");
        require (Post::untouched (at.block (replacing)), "for each of them"); // and so each is known to be back
        require (at.pair.post.postOutputReturned(), "and only now it may be called restored");
        // Finding 68: made one second after the return, called for the first time ten seconds later.
        at.pair.clock.advance (std::chrono::seconds (1));
        typename Post::Endpoint late;
        at.pair.clock.advance (std::chrono::seconds (11));
        require (at.rises (late), "a POST that replaced a returning one rises whenever it is called");
        at.next();
        require (Post::untouched (at.block (late)), "once");
        at.pair.clock.advance (std::chrono::seconds (11)); // nothing has returned in the last ten
        typename Post::Endpoint unrelated;
        require (Post::untouched (at.block (unrelated)), "a POST made later is never touched");
    }
    {
        // Finding 70: PRE has stopped, POST still records the end of the take. An
        // accepted press returns the output in the next block; a refused one never does.
        Post at (id, "5f1c2a4e-aaaa-4c8e-9d2b-0a1b2c3d4e5f", returning);
        bool accepted = false;
        for (int i = 0; i < 400 && ! accepted; ++i)
        {
            stoppedRealTime();
            at.pair.tick();
            at.pair.block();
            if (at.pair.preOut != 0.0f) continue;
            require (at.pair.post.ownsPostOutput(), "POST stays muted after PRE until it is asked");
            require (! at.pair.wasRevoked, "the command that mutes it is still in force");
            accepted = Post::release (at.pair.post);
        }
        require (accepted, "a press while POST records its tail is accepted");
        require (at.rises (at.pair.post), "and honoured in the next block");
    }
    {
        // Stopped and then played: 4 s in all, no sound before and a rise after them.
        Post at (id, "6f1c2a4e-aaaa-4c8e-9d2b-0a1b2c3d4e5f", returning);
        require (at.stop(), "stop accepted");
        at.pair.play (5); // PRE answers the stop
        at.frames = at.small;
        int muted = 0;
        std::vector<double> heard;
        while (Post::silent (heard = at.block (at.pair.post, true)) && muted * at.frames < 6 * 48000)
        {
            ++muted; at.next();
            if (muted * at.frames % 5120 < at.frames)
            {
                // The news of PRE's stop comes through a real thread. 5120 frames are 107 ms for
                // a user; with 2 ms a loaded machine heard it several ticks late, and the 4 s with it.
                std::this_thread::sleep_for (std::chrono::milliseconds (muted * at.frames < 4 * 5120 ? 40 : 2));
                at.pair.tick();
            }
        }
        // PRE's answer and the block that brings the news are not counted.
        std::cout << "  returned after " << muted * at.frames << " of 192000 frames, " << sizeof (Sample) * 8 << " bit\n" << std::flush;
        require (muted * at.frames >= 4 * 48000 && muted * at.frames < 4 * 48000 + 48000 / 4, "playing 4 s returns the output");
        require (at.rises (at.pair.post, heard), "from zero");
    }
}
inline void verifyPostReturnCases (hypha::signal_product::EndpointIdentity id)
{
    const auto described = describedStopped (id, "Logic Pro", "AUHostVersion 0x000c0400", 1);
    for (const int channels : { 2, 1 })
        for (const int returning : { 1024, 512, 128, 64 })
        {
            std::cout << "POST return " << channels << " ch, " << returning << " frames\n" << std::flush;
            verifyPostReturnPcm<float> (described, channels, returning);
            verifyPostReturnPcm<double> (described, channels, returning);
        }
}
