#pragma once
#include "../src/MeasureResultReadback.h"
#include <vector>

namespace hypha::tests
{
template <class Verify>
void verifyStagedReadback (Verify verify)
{
    using namespace hypha::measure_file;
    // Distinct bytes in each read and an uneven final chunk catch accidental zero padding.
    std::vector<std::uint8_t> intended (8193);
    for (std::size_t i = 0; i < intended.size(); ++i) intended[i] = static_cast<std::uint8_t> ((i * 13 + i / 7) % 251);
    const auto compare = [&] (const auto& observed, unsigned maximumRead) {
        std::size_t at = 0;
        return exactStagedBytes (intended.data(), intended.size(), [&] (void* dest, int n) {
            const auto count = std::min ({ static_cast<std::size_t> (n), std::size_t (maximumRead), observed.size() - at });
            if (count == 0) return 0;
            std::memcpy (dest, observed.data() + at, count);
            at += count;
            return static_cast<int> (count);
        });
    };
    verify (compare (intended, 4096));
    verify (compare (intended, 7));
    auto mutated = intended; mutated.at (4096) ^= 1;
    verify (! compare (mutated, 4096)); // same size, different result
    auto shortFile = intended; shortFile.pop_back();
    verify (! compare (shortFile, 4096));
    auto longer = intended; longer.push_back (0);
    verify (! compare (longer, 4096));
    verify (! exactStagedBytes (intended.data(), intended.size(), [] (void*, int) { return -1; }));
    verify (! exactStagedBytes (intended.data(), intended.size(), [] (void*, int n) { return n + 1; }));
    unsigned calls = 0;
    auto shouldNotRead = [&] (void*, int) { ++calls; return 0; };
    verify (! exactStagedBytes (nullptr, intended.size(), shouldNotRead));
    verify (! exactStagedBytes (intended.data(), 0, shouldNotRead));
    verify (! exactStagedBytes (intended.data(), maximumResultBytes + 1, shouldNotRead));
    verify (calls == 0);
}
}
