#include "../../src/signal/HostBuffer.h"
#include "../../src/signal/PassiveObservation.h"
#include <array>
#include <cassert>
#include <iostream>

using namespace hypha::signal_product;
namespace
{
struct Host { const char* label; unsigned wrapper, source; };
constexpr std::array<Host, 8> hosts{{
    {"Logic AU", 1, 2}, {"REAPER VST3", 2, 1}, {"Cubase VST3", 2, 1},
    {"Studio Pro VST3", 2, 1}, {"Sonar VST3", 2, 1}, {"Pro Tools AAX", 3, 3},
    {"Ableton Live VST3", 2, 1}, {"Bitwig VST3", 2, 1}
}};
struct Case { const char* label; unsigned transport, bypass, offline; bool ready; };
constexpr std::array<Case, 6> states{{
    {"known stopped", 1, 0, 0, true}, {"playing", 2, 0, 0, false},
    {"unknown transport", 0, 0, 0, false}, {"bypassed", 1, 1, 0, false},
    {"offline", 1, 0, 1, false}, {"stopped again", 1, 0, 0, true}
}};
}
int main()
{
    unsigned cases = 0;
    for (auto host : hosts)
        for (auto rate : {44100u, 48000u, 96000u})
            for (auto pair : {std::array<unsigned, 2>{512, 256}, {528, 528}, {2048, 1024}, {4096, 4096}})
                for (bool pdcOnly : {false, true})
                    for (auto c : states)
                    {
                        const auto [configured, callback] = pair;
                        PassiveObservation ingress;
                        NativeBlockFacts f {};
                        f.tick = 980000000; f.prepare = 7; f.wrapper = static_cast<std::uint8_t> (host.wrapper);
                        f.source = static_cast<std::uint8_t> (pdcOnly ? 0 : host.source);
                        f.rate = rate; f.frames = callback;
                        f.channels = 2; f.precision = 32; f.positionValid = 1;
                        f.transport = static_cast<std::uint8_t> (c.transport); f.recording = 1;
                        f.bypass = static_cast<std::uint8_t> (c.bypass);
                        f.offline = static_cast<std::uint8_t> (c.offline);
                        assert (! ingress.observeNativeBlock (f));
                        f.tick += 10000000; f.render += callback;
                        const bool fresh = c.ready && ! pdcOnly;
                        assert (ingress.observeNativeBlock (f) == fresh);
                        HostEvidence observed {};
                        assert (ingress.read (observed, f.tick + 1) == fresh);
                        assert (! ingress.read (observed, f.tick + 100000000));
                        BufferEvidence valid {configured, 8, f.prepare, f.tick, BufferSource::logicDevice, true};
                        assert (freshConfiguredBuffer (valid, f.prepare, f.tick + 250000000, 8));
                        assert (! freshConfiguredBuffer (valid, f.prepare, f.tick + 250000001, 8));
                        assert (! freshConfiguredBuffer (valid, f.prepare + 1, f.tick, 8));
                        assert (! freshConfiguredBuffer (valid, f.prepare, f.tick, 9));
                        valid.source = BufferSource::unknown;
                        assert (! freshConfiguredBuffer (valid, f.prepare, f.tick, 8));
                        if (fresh)
                        {
                            HostEvidence rebound {};
                            assert (ingress.read (rebound, f.tick));
                            assert (sameStoppedProcessingShape (observed, rebound));
                            ++rebound.frames;
                            assert (! sameStoppedProcessingShape (observed, rebound));
                            rebound = observed; ++rebound.clockEpoch;
                            assert (! sameStoppedProcessingShape (observed, rebound));
                        }
                        ++cases;
                    }
    std::cout << cases << " synthetic C++ host-shape, configured-buffer and stopped-callback cases (no run grant)\n";
}
