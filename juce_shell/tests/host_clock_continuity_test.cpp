// The project positions Ableton Live 10 Lite gave a VST3 on 2026-12-23 (48 kHz, 512 frames,
// 120 bpm, no loop, 15 s from sample 96000): 1415 contiguous blocks, 195 of them one sample low.
#include "../src/HostClockContinuity.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace
{
constexpr int liveBlocks = 1415, liveFrames = 512;
constexpr std::int64_t liveStart = 96000;
constexpr int liveLow[] {
    7, 10, 13, 27, 30, 35, 38, 41, 44, 61, 63, 66, 119, 122, 147, 150,
    153, 178, 181, 184, 188, 191, 194, 197, 200, 203, 206, 209, 212, 215, 235, 238,
    241, 244, 247, 249, 250, 253, 256, 259, 262, 265, 268, 271, 274, 277, 280, 294,
    297, 300, 303, 306, 309, 311, 312, 315, 318, 321, 324, 356, 359, 362, 365, 368,
    371, 467, 498, 529, 560, 588, 591, 594, 597, 600, 603, 606, 609, 612, 615, 618,
    619, 621, 622, 624, 627, 630, 633, 636, 639, 642, 645, 648, 651, 654, 657, 660,
    663, 666, 669, 672, 675, 678, 681, 684, 709, 712, 715, 718, 721, 724, 727, 730,
    733, 736, 739, 740, 742, 743, 745, 746, 748, 754, 757, 760, 763, 766, 769, 772,
    775, 778, 781, 784, 787, 790, 793, 796, 799, 802, 805, 808, 816, 819, 822, 825,
    828, 831, 834, 934, 996, 1055, 1058, 1117, 1120, 1176, 1179, 1182, 1235, 1238, 1241, 1244,
    1297, 1300, 1303, 1306, 1309, 1314, 1315, 1320, 1321, 1326, 1327, 1332, 1333, 1338, 1339, 1344,
    1345, 1350, 1351, 1356, 1357, 1359, 1362, 1363, 1365, 1368, 1369, 1371, 1375, 1381, 1387, 1393,
    1399, 1405, 1411
};
int failures = 0;
void check (bool ok, const char* what) { if (! ok) { ++failures; std::printf ("FAIL %s\n", what); } }

std::vector<std::int64_t> liveRun()
{
    std::vector<std::int64_t> run;
    for (int i = 0; i < liveBlocks; ++i) run.push_back (liveStart + std::int64_t { i } * liveFrames);
    for (const int i : liveLow) --run[static_cast<std::size_t> (i)];
    return run;
}
// The same strict rule as transport_block_ffi.rs: previous position + previous frames.
int breaks (const std::vector<std::int64_t>& run, int frames, std::size_t from, bool align)
{
    hypha::HostClockContinuity clock;
    int count = 0;
    std::int64_t next = 0;
    for (std::size_t i = from; i < run.size(); ++i)
    {
        const auto at = align ? clock.align (true, true, run[i], frames) : run[i];
        if (i != from && at != next) ++count;
        next = at + frames;
    }
    return count;
}
}

int main()
{
    const auto live = liveRun();
    check (breaks (live, liveFrames, 0, false) == 356, "the recorded run breaks 356 times when read literally");
    check (breaks (live, liveFrames, 0, true) == 0, "the recorded run is one run");
    // PRE and POST may start on different blocks: at most one break each, and the same origin.
    for (std::size_t from = 0; from + 40 < live.size(); ++from)
    {
        check (breaks (live, liveFrames, from, true) <= 1, "joining the run anywhere costs one break at most");
        hypha::HostClockContinuity late;
        std::int64_t last = 0;
        for (std::size_t i = from; i < from + 40; ++i) last = late.align (true, true, live[i], liveFrames);
        check (last == liveStart + static_cast<std::int64_t> (from + 39) * liveFrames, "both ends agree on the true sample");
    }
    using Clock = hypha::HostClockContinuity;
    {   // Exact hosts are untouched, whatever the block sizes.
        Clock c; std::int64_t at = 1000;
        for (const int frames : { 512, 31, 257, 1024, 1, 64 })
        { check (c.align (true, true, at, frames) == at, "an exact host is unchanged"); at += frames; }
    }
    {   // Real moves are taken as reported.
        for (const std::int64_t to : { std::int64_t { 1510 }, std::int64_t { 1514 }, std::int64_t { 0 }, std::int64_t { 90000 }, std::int64_t { -512 } })
        { Clock c; (void) c.align (true, true, 1000, 512); check (c.align (true, true, to, 512) == to, "a move of two samples or more is a move"); }
    }
    {   // Drift is not absorbed.
        Clock c; (void) c.align (true, true, 1000, 512);
        check (c.align (true, true, 1511, 512) == 1512, "one low sample is held");
        check (c.align (true, true, 2022, 512) == 2022, "two low samples are a move");
    }
    {   // One above: the first block was low. Adopted once, then steady.
        Clock c; (void) c.align (true, true, 999, 512);
        check (c.align (true, true, 1512, 512) == 1512, "a higher origin is adopted");
        check (c.align (true, true, 2023, 512) == 2024, "and then kept");
    }
    {   // A shift that stays is taken after 32 blocks.
        Clock c; std::int64_t at = 1000; (void) c.align (true, true, at, 512); int held = 0;
        for (int i = 0; i < 40; ++i) { at += 512; if (c.align (true, true, at - 1, 512) == at) ++held; }
        check (held == Clock::maximumHeldBlocks, "a lasting shift is not hidden");
    }
    {   // Stop, a missing position and an empty block forget the run.
        for (int kind = 0; kind < 3; ++kind)
        {
            Clock c; (void) c.align (true, true, 1000, 512);
            (void) c.align (kind != 0, kind != 1, 1512, kind == 2 ? 0 : 512);
            check (c.align (true, true, 2023, 512) == 2023, "nothing is held across a stop");
        }
    }
    {   // Ends of the range.
        Clock c; const auto top = std::numeric_limits<std::int64_t>::max(), low = std::numeric_limits<std::int64_t>::min();
        check (c.align (true, true, top, 512) == top && c.align (true, true, low, 512) == low
            && c.align (true, true, low + 511, 512) == low + 512, "no overflow");
    }
    std::printf (failures == 0 ? "host clock continuity: all passed\n" : "host clock continuity: %d failed\n", failures);
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
