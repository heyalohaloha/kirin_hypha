#pragma once
// The cards of one real QUICK run (Bitwig, 2026-12-23, 31 of 34): every row's
// press must open the measurement whose value that row shows.
#include "../src/HyphaObservatoryView.h"
#include "../src/signal/ProductLevelSeries.h"
#include "../src/signal/ProductToneGroup.h"
#include "../src/signal/ProductStereoSeries.h"
#include "../src/signal/ProductMeasurementSeries.h"
#include "../src/signal/ProductAutoRows.h"
#include "../src/signal/ProductSpectralSeries.h"
#include <memory>

namespace hypha::tests
{
namespace real_run_1223
{
struct Item { unsigned kind, ordinal, qualifier, measured, missing, take; std::uint32_t frames; double peak, hz, value, input, thd; unsigned gaps; };
inline constexpr Item items[] {
    {10,2,0,2,0,27,4096u,-60,0,0,0,0,1},
    {23,3,0,3,0,33,131072u,-18,0,54559,0,0,33},
    {13,4,0,4,0,39,192000u,-18,0,1,0,0,1},
    {11,5,1,5,0,45,48000u,-24,101,0,-24,-171.465074,1},
    {11,6,1,6,0,51,48000u,-12,101,0,-12,-172.440729,1},
    {11,7,1,7,0,57,48000u,-18,101,0,-3.14737125e-10,-174.491485,1},
    {11,8,1,8,0,63,48000u,-24,1016,0,-24,-172.445358,1},
    {11,9,1,9,0,69,48000u,-12,1016,0,-12,-176.608309,1},
    {11,10,1,10,0,75,48000u,-18,1016,0,1.53262691e-09,-180.18166,1},
    {11,11,3,11,0,81,48000u,-24,8127,0,-24,0,1},
    {11,12,3,12,0,87,48000u,-12,8127,0,-12,0,1},
    {11,13,3,13,0,93,48000u,-18,8127,0,-2.09890327e-09,0,1},
    {12,14,4,14,0,99,48000u,-42,1000,0,-42.0000001,0,1},
    {12,15,4,15,0,105,48000u,-36,1000,0,-35.9999999,0,1},
    {12,16,4,16,0,111,48000u,-30,1000,0,-30.0000001,0,1},
    {12,17,4,17,0,117,48000u,-24,1000,0,-24,0,1},
    {12,18,4,18,0,123,48000u,-18,1000,0,-18.0000002,0,1},
    {12,19,4,19,0,129,96000u,-12,1000,0,-12.0000001,0,1},
    {12,20,4,20,0,135,96000u,-6,1000,0,-6.00000006,0,1},
    {12,21,4,21,0,141,96000u,-18,1000,0,-8.26770612e-08,0,1},
    {22,22,0,21,1,147,48000u,-18,0,0,0,0,1},
    {19,23,1,22,1,153,48000u,-12,0,0,0,0,1},
    {27,24,1,23,1,159,65536u,-18,999.755859,-182.622388,0,0,1},
    {25,25,6,24,1,165,131072u,-18,0,0,0,0,1},
    {37,26,0,24,2,171,48000u,-18,0,0,0,0,5},
    {39,27,0,24,3,177,48000u,-18,0,0,0,0,21},
    {32,28,31,25,3,183,131072u,-18,0,31,0,0,53},
    {33,29,31,26,3,189,131072u,-18,0,31,0,0,53},
    {34,30,31,27,3,195,131072u,-18,0,31,0,0,53},
    {35,31,31,28,3,201,131072u,-18,0,31,0,0,53},
    {16,32,1,29,3,207,192000u,-8.88,0,0,0,0,21},
    {14,33,1,31,3,213,48000u,-18,12000,0,0,0,21}
};
inline measure_face::AutoSnapshot view (measure_face::SessionStage* last = nullptr, void (*rows) (signal_product::NativeResult&) = nullptr)
{
    using namespace signal_product;
    measure_face::AutoSnapshot out;
    std::vector<FloorUse> bounds;
    HostEvidence host {};
    host.rate = 48000;
    host.buffer = 512;
    host.wrapper = 2;
    std::snprintf (host.executable, sizeof (host.executable), "%s", "Bitwig Studio");
    for (const auto& item : items)
    {
        NativeResult p;
        p.session = p.run = 5;
        p.plan = 1;
        p.receipt = item.take;
        p.seed = 5;
        p.kind = item.kind;
        p.ordinal = item.ordinal;
        p.qualifier = item.qualifier;
        p.measured = item.measured;
        p.missing = item.missing;
        p.total = 34;
        p.count = 3;
        p.frames = item.frames;
        p.peak = item.peak;
        p.hz = item.hz;
        p.value = p.low = p.high = item.value;
        p.measuredInput = item.input;
        p.digest.fill (1);
        p.gaps = item.gaps;
        p.finished = item.ordinal == 33 ? 1u : 0u;
        if (item.kind == 11 || item.kind == 12) p.levels[2][3] = 1.;
        if (item.kind == 11 || item.kind == 27) p.levels[0] = { item.kind == 27 ? item.value : item.thd, 0., 20000. };
        if (item.kind == 23) p.levels[0][0] = item.value;
        if (rows) rows (p); // the columns are not in a saved file: a test supplies them
        if (! appendAuto (out, p, host, bounds)) std::cerr << "rejected ordinal " << item.ordinal << '\n';
    }
    if (last) *last = out.stage;
    resultLinks (out, bounds, [] (const measure_face::AutoSnapshot&, measure_face::SignalSnapshot&) {});
    out.revision = 1;
    return out;
}
}
}
