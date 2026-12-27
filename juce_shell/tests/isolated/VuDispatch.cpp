#include "HyphaVuLiveTap.h"
#include "HyphaVuWholeCallback.h"
#include <cassert>
#include <cstring>

void verifyVuDispatch()
{
    using namespace hypha::hybrid_vu;
    std::array<float, 8192> input {};
    input.fill (0.125f);
    const auto original = input;
    for (int rate : { 44100, 48000, 96000 })
        for (int frames : { 64, 128, 256, 512, 1024, 2048, 4096 })
            for (int channels : { 1, 2 })
            {
                LiveTap tap;
                tap.prepare (rate, frames);
                const auto span = 1'000'000'000ull * static_cast<unsigned> (frames) / static_cast<unsigned> (rate);
                const auto started = 1'000'000'000ull;
                const auto slices = wantsWholeCallbackSlices (false, 0, frames, frames, false, true, true, rate);
                unsigned count = 0;
                double previous = 0.0;
                tap.pushWithSlices (input.data(), frames, channels, true, true, 0, started, true, slices,
                    [&] (const LiveReading& point) noexcept {
                        assert (point.wallNanos == started && point.feeding && point.coherent);
                        assert (point.aheadSeconds > previous && point.aheadSeconds < static_cast<double> (span) * 1e-9);
                        assert (point.needles[0].value > 0);
                        previous = point.aheadSeconds;
                        ++count;
                    });
                static_assert (std::is_trivially_copyable_v<LiveCheckpoint>);
                static_assert (sizeof (LiveCheckpoint) * 25 < sizeof (LiveReading));
                LiveTap lean;
                lean.prepare (rate, frames);
                std::array<LiveCheckpoint, LiveReading::maxWireIntermediate> shipping {};
                unsigned n = 0;
                lean.pushWithSlices (input.data(), frames, channels, true, true, 0, started, true, slices,
                    [&] (const LiveCheckpoint& point) noexcept {
                        assert (n < shipping.size());
                        shipping[n++] = point;
                    });
                assert (n == count);
                const auto now = lean.reading();
                assert (now.coherent && now.feeding && now.wallNanos == started);
                for (unsigned i = 0; i < n; ++i) {
                    // For these block sizes the official local and wire grids coincide.
                    const auto& local = now.checkpoints[i + 1];
                    assert (shipping[i].aheadSeconds == local.aheadSeconds);
                    for (int ch = 0; ch < channels; ++ch) {
                        assert (shipping[i].needles[ch].value == local.needles[ch].value);
                        assert (shipping[i].needles[ch].velocity == local.needles[ch].velocity);
                    }
                }
                const auto measured = tap.reading();
                assert (measured.wallNanos == started && measured.coherent && measured.feeding);
                assert (now.aheadSeconds == measured.aheadSeconds);
                for (int ch = 0; ch < channels; ++ch)
                    assert (now.needles[ch].value == measured.needles[ch].value
                            && now.needles[ch].velocity == measured.needles[ch].velocity);
                assert (std::abs (measured.aheadSeconds - static_cast<double> (span) * 1e-9) < 1e-12);
                assert (count <= LiveReading::maxWireIntermediate);
                assert ((1u + count) * static_cast<unsigned> (rate) >= 30u * static_cast<unsigned> (frames));
                assert (std::memcmp (input.data(), original.data(), sizeof (float) * input.size()) == 0);
                static_assert (sizeof (LiveTap::EndpointReading) * 15 < sizeof (LiveReading));
                const auto sameEndpoint = [&] {
                    const auto full = tap.reading();
                    const auto endpoint = tap.readEndpoint();
                    assert (full.coherent == endpoint.coherent && full.feeding == endpoint.feeding
                        && full.wallNanos == endpoint.wallNanos && full.aheadSeconds == endpoint.aheadSeconds
                        && full.channels == endpoint.channels);
                    for (int ch = 0; ch < channels; ++ch)
                        assert (full.needles[ch].value == endpoint.needles[ch].value
                            && full.needles[ch].velocity == endpoint.needles[ch].velocity);
                };
                sameEndpoint();
                tap.interrupt();
                sameEndpoint();
                assert (! tap.readEndpoint().feeding);
                assert (! tap.reading().feeding);
                tap.push (input.data(), frames, channels, true, true, frames, started + span, true);
                assert (tap.reading().feeding && tap.reading().wallNanos == started + span);
            }
}
