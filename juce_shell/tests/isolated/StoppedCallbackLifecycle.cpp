#include "../../src/signal/PassiveObservation.h"
#include <array>
#include <cassert>
#include <iostream>

int main()
{
    using namespace hypha::signal_product;
    unsigned tested = 0;
    for (const auto& shape : {std::array<unsigned, 3>{1, 2, 512}, {2, 1, 528}, {3, 3, 1024}})
        for (auto change : {1, 2, 3, 4, 5, 6})
        {
            NativeBlockFacts facts {};
            facts.tick = 1000000000; facts.rate = 48000;
            facts.frames = shape[2]; facts.prepare = 1;
            facts.wrapper = static_cast<std::uint8_t> (shape[0]); facts.source = static_cast<std::uint8_t> (shape[1]);
            facts.precision = 32; facts.channels = 2; facts.positionValid = 1;
            facts.transport = 1; facts.recording = 1;
            PassiveObservation state;
            const auto send = [&] {
                const auto ready = state.observeNativeBlock (facts);
                facts.render += facts.frames; facts.tick += 10000000;
                return ready;
            };
            assert (! send());
            assert (send());
            HostEvidence old {};
            assert (state.read (old, facts.tick));
            NativeBlockFacts original = facts;
            if (change == 1) facts.transport = 2;
            if (change == 2) facts.bypass = 1;
            if (change == 3) facts.offline = 1;
            if (change == 4) facts.prepare += 1;
            if (change == 5) facts.frames += 32;
            if (change == 6) facts.rate = 96000;
            assert (! send());
            HostEvidence stopped {};
            assert (! state.read (stopped, facts.tick));
            if (change <= 3)
            {
                // The same instance gets an actual new stopped callback;
                // playback, bypass and offline are not themselves recovery.
                original.tick = facts.tick; original.render = facts.render; facts = original;
                assert (! send());
            }
            assert (send());
            assert (state.read (stopped, facts.tick));
            assert (stopped.clockEpoch != old.clockEpoch);
            assert (stopped.frames == facts.frames && stopped.rate == facts.rate && stopped.prepare == facts.prepare);
            ++tested;
        }
    std::cout << tested << " same-instance stop and format transition cases; no native run grant\n";
}
