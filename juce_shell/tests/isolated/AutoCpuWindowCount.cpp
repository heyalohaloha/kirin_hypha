#include "../../src/signal/AutoCpuWindowCount.h"
#include <array>
#include <iostream>
#include <limits>

using namespace hypha::signal_product;

int main()
{
    unsigned checks = 0, failures = 0;
    const auto expect = [&] (bool ok, const char* kind, unsigned block) {
        ++checks;
        if (!ok) { ++failures; std::cerr << kind << ' ' << block << '\n'; }
    };
    for (const auto& [block, expected] : std::array<std::array<unsigned, 2>, 7> {{
        {32, 200}, {64, 200}, {128, 200}, {256, 200}, {512, 200}, {1024, 187}, {2048, 93},
    }})
    {
        expect (autoCpuExpectedBlocks (192000, block) == expected, "complete span", block);
        expect (autoCpuHasExpectedBlocks (192000, block, expected), "whole", block);
        expect (! autoCpuHasExpectedBlocks (192000, block, expected - 1), "missing tail", block);
        expect (! autoCpuHasExpectedBlocks (192000, block, expected + 1), "outside", block);
        expect (! autoCpuHasExpectedBlocks (192000, block, std::numeric_limits<double>::quiet_NaN()), "unknown", block);
    }
    expect (autoCpuExpectedBlocks (88 * 2048 - 1, 2048) == 0, "minimum coverage", 2048);
    expect (autoCpuExpectedBlocks (88 * 2048, 2048) == 88, "minimum coverage", 2048);
    expect (autoCpuExpectedBlocks (192000, 0) == 0, "unknown block", 0);
    // What Rust counts is the whole take: marker (4096) and programme (4 s).
    for (const auto& [block, expected] : std::array<std::array<unsigned, 2>, 4> {{ {512, 200}, {1024, 191}, {2048, 95}, {4096, 0} }})
        expect (autoCpuExpectedBlocks (autoCpuWindowFrames (192000, 196096.), block) == expected, "whole take", block);
    for (const double other : { 0., 191999., 196097., 196095.5, -1., 1.e12, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity() })
        expect (autoCpuWindowFrames (192000, other) == 0, "not this take", 0);
    expect (autoCpuWindowFrames (0, 4096.) == 0 && autoCpuWindowFrames (192000, 192000.) == 192000, "programme alone", 0);
    std::cout << checks - failures << '/' << checks << " CPU window display count checks\n";
    return failures ? 1 : 0;
}
