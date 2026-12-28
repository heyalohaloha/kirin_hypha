#pragma once
#include "kirin_hypha_watch_metadata.h"

static void verifyVeryLargeActualCheckpointCadence()
{
    using namespace hypha::hybrid_vu;
    constexpr std::uint64_t stamp = 1'000'000'000;
    for (const int rate : { 44100, 48000, 96000 })
        for (const int frames : { 4096, 8192, 16384, 32768 })
            for (const bool remote : { false, true })
            {
                LiveTap tap;
                tap.prepare (rate, frames);
                tap.setEnabled (true);
                // The silence precedes a late onset. A final value cannot stand in for it.
                std::vector<float> input (frames, .0f);
                std::fill (input.begin() + frames * 3 / 5, input.end(), .1f);
                unsigned sent = 0;
                std::array<std::int32_t, KIRIN_HYPHA_VU_BATCH_POINTS> wire {};
                tap.pushWithSlices (input.data(), frames, 1, true, true, 0, stamp, remote, true,
                    [&] (const LiveReading& point) {
                        const auto us = static_cast<std::int32_t> (point.aheadSeconds * 1000000.0);
                        require (sent < KIRIN_HYPHA_VU_BATCH_POINTS && (sent == 0 || wire[sent - 1] < us),
                                 "wire quantisation retains strictly ordered interior offsets");
                        wire[sent++] = us;
                    });
                const auto reading = tap.reading();
                require (reading.feeding && reading.coherent && reading.checkpointCount > 1, "the real callback stores time checkpoints");
                require (sent <= KIRIN_HYPHA_VU_BATCH_POINTS
                    && (remote ? sent > 0 && sent <= reading.checkpointCount - 1 : sent == 0),
                    "the local queue cannot cause Watch v1 to discard its independently bounded batch");
                const auto terminalUs = static_cast<int> (reading.aheadSeconds * 1000000.0);
                require (sent == 0 || wire[sent - 1] < terminalUs, "the last interior point precedes terminal on the wire");
                double largestGap = 0.0;
                double previous = 0.0;
                for (unsigned i = 1; i < reading.checkpointCount; ++i)
                {
                    const double next = reading.checkpoints[i].aheadSeconds;
                    require (next > previous, "measured, not invented, checkpoints remain ordered");
                    largestGap = std::max (largestGap, next - previous);
                    previous = next;
                }
                require (reading.aheadSeconds > previous, "terminal comes after the last checkpoint");
                largestGap = std::max (largestGap, reading.aheadSeconds - previous);
                require (largestGap < 1.0 / 30, "real local large-buffer observations meet 30 Hz, not UI repaint alone");
                double wireGap = 0.0;
                if (sent > 0)
                {
                    int last = 0;
                    for (unsigned point = 0; point < sent; ++point)
                    {
                        wireGap = std::max (wireGap, (wire[point] - last) / 1000.0);
                        last = wire[point];
                    }
                    wireGap = std::max (wireGap, (terminalUs - last) / 1000.0);
                }
                std::cout << rate << '\t' << frames << '\t' << remote << '\t' << sent
                          << '\t' << largestGap * 1000.0 << '\t' << wireGap << '\n';
                NeedleMotionPair local;
                local.setVisible (true);
                local.accept (reading, stamp);
                require (local.position (0) == 0 && local.active(), "a real future sample is not visible at callback ingress");
                local.tick (0.0);
                local.tick (reading.aheadSeconds / 2.0);
                require (local.position (0) == 0, "late tone does not move the needle during its preceding silence");
                local.tick (reading.aheadSeconds / 2.0 + .00000001);
                require (std::abs (local.position (0) - reading.needles[0].value) < 1.e-6, "terminal still reaches the same physical needle state");
                tap.interrupt();
                require (!tap.reading().feeding && !tap.reading().checkpointCount, "transport interruption does not offer the old batch again");
            }
    std::cout << "4096/8192/16384/32768 x 44.1/48/96 kHz: 24 local and v1 boundary fixtures PASS\n";
}
