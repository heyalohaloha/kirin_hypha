#include "../src/HyphaPlaybackHostObservation.h"
#include <cassert>

int main()
{
    using namespace hypha::playback_host;
    constexpr auto playing = observe (Transport::playing, Timeline::project, true,
                                     5400, 256, 44100, false);
    static_assert (playing.transport == Transport::playing && playing.positionValid == 1
                   && playing.projectFrame == 5400 && playing.frames == 256 && playing.sampleRate == 44100);
    constexpr auto stopped = observe (Transport::stopped, Timeline::unavailable, false,
                                     100, 0, 48000, false);
    static_assert (stopped.transport == Transport::stopped && stopped.positionValid == 0);
    constexpr auto renderer = observe (Transport::playing, Timeline::renderer, true,
                                      200, 128, 48000, false);
    static_assert (renderer.transport == Transport::playing && renderer.positionValid == 0);
    constexpr auto absent = observe (Transport::unknown, Timeline::renderer, true,
                                    200, 128, 48000, false);
    static_assert (absent.transport == Transport::unknown && absent.positionValid == 0);
    constexpr auto offline = observe (Transport::playing, Timeline::project, true,
                                     -50, 256, 96000, true);
    static_assert (offline.offline == 1 && offline.projectFrame == -50);
    const auto seek = observe (Transport::playing, Timeline::project, true, 0, 256, 44100, false);
    assert (seek.projectFrame == 0 && seek.positionValid == 1);
}
