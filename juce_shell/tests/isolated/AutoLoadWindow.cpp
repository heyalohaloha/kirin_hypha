// The processing time arrives with the last measured item. Its blocks are
// counted over the whole take, sync marker included, so from 1024 samples a
// block the count is not the programme's alone (Pro Tools 26.4, 2026-12-24:
// device 512, blocks of 1024; the run ended at 32 of 34 with nothing to save).
#include "../../src/HyphaObservatoryView.h"
#include "../../src/signal/ProductLevelSeries.h"
#include "../../src/signal/ProductToneGroup.h"
#include "../../src/signal/ProductStereoSeries.h"
#include "../../src/signal/ProductMeasurementSeries.h"
#include "../../src/signal/ProductAutoCommit.h"
#include "../../src/signal/ProductSpectralSeries.h"
#include "../../src/measure/AutoEndCopy.h"
#include <iostream>

static int failures = 0;
static void require (bool ok, const char* what)
{
    if (! ok) { ++failures; std::cerr << "FAIL " << what << '\n'; }
}

namespace hypha::tests::auto_load_window
{
using namespace signal_product;

inline NativeResult item (unsigned kind, unsigned ordinal, unsigned rate, unsigned measured)
{
    NativeResult p;
    p.session = p.run = 5;
    p.plan = 1;
    p.receipt = 30 + ordinal;
    p.seed = 5;
    p.kind = kind;
    p.ordinal = ordinal;
    p.qualifier = kind == 13 ? 0 : 1;
    p.measured = measured;
    p.total = 3;
    p.count = 3;
    p.frames = kind == 13 ? 4 * rate : rate;
    p.peak = -18;
    p.hz = kind == 13 ? 0 : 12000;
    p.value = p.low = p.high = kind == 13 ? 1. : 0.;
    p.digest.fill (1);
    p.gaps = 1;
    return p;
}

inline measure_face::AutoSnapshot run (unsigned rate, unsigned block, double window, double counted, bool& taken)
{
    HostEvidence host {};
    host.rate = rate;
    host.buffer = 512;
    host.wrapper = 3;
    measure_face::AutoSnapshot out;
    std::vector<FloorUse> bounds;
    auto pink = item (13, 1, rate, 1);
    pink.levels[0] = { 0.5, 0.75, counted, double (block), double (rate) };
    pink.levels[1][0] = window;
    auto last = item (14, 2, rate, 3);
    last.gaps |= 3u << 9; // the CPU item, 3 of 3, is settled with this one
    last.finished = 1;
    taken = commitAuto (out, pink, host, bounds) && commitAuto (out, last, host, bounds);
    return out;
}

inline const measure_face::ObservedPoint* load (const measure_face::AutoSnapshot& out)
{
    for (const auto& p : out.points) if (p.selection.recipeCode == 44) return &p;
    return nullptr;
}
}

int main()
{
    using namespace hypha::tests::auto_load_window;
    using hypha::measure_face::SessionStage;
    int counted = 0;
    for (const unsigned rate : { 44100u, 48000u, 88200u, 96000u, 176400u, 192000u })
        for (const unsigned block : { 64u, 128u, 256u, 512u, 1024u, 2048u, 4096u })
        {
            const unsigned window = 4 * rate + 4096;
            const unsigned blocks = juce::jmin (200u, window / block);
            if (blocks < 88) continue; // the measuring side says COUNT itself
            bool taken = false;
            const auto out = run (rate, block, window, blocks, taken);
            require (taken && out.stage == SessionStage::complete && out.status == "COMPLETE  HW UNCALIBRATED" && out.measured == 3,
                     "the last item ends the list at any block size");
            const auto* cpu = load (out);
            require (cpu != nullptr && (*cpu->levels)[0][2] == blocks && cpu->delta == 0.5, "with the time and count that were measured");
            ++counted;
        }
    require (counted == 39, "every rate and block size that has enough blocks");

    // A time that cannot be shown costs the CPU item, and nothing else.
    for (const auto& wrong : { std::pair<double, double> { 196096., 187. }, { 192000., 191. }, { 0., 191. }, { 200000., 195. }, { 196095.5, 191. } })
    {
        bool taken = false;
        const auto out = run (48000, 1024, wrong.first, wrong.second, taken);
        require (taken && out.stage == SessionStage::complete && load (out) == nullptr && out.points.size() == 2,
                 "a time that cannot be shown never costs the last item");
        require (out.measured == 2 && out.decided == 3 && out.status == "PARTIAL 1  CPU STATE UNKNOWN COUNT  HW UNCALIBRATED",
                 "and the list says which one is missing");
    }

    // Anything else refused leaves the list exactly as it was.
    HostEvidence host {};
    host.rate = 48000;
    host.buffer = 512;
    host.wrapper = 3;
    hypha::measure_face::AutoSnapshot out;
    std::vector<FloorUse> bounds;
    require (commitAuto (out, item (13, 1, 48000, 1), host, bounds), "the first item");
    const auto rows = out.rows.size(), points = out.points.size();
    auto broken = item (14, 2, 48000, 2);
    broken.qualifier = 99;
    require (! commitAuto (out, broken, host, bounds) && out.rows.size() == rows && out.points.size() == points
             && out.measured == 1 && out.lastOrdinal == 1 && out.stage == SessionStage::measuring, "a refused item leaves no trace");
    require (hypha::measure_face::autoEndKind (wait_cause::Cause::measurementRejected) == hypha::measure_face::AutoEndKind::lastUnread,
             "and its end has a name");
    std::cout << counted << " whole takes, " << failures << " failures\n";
    return failures ? 1 : 0;
}
