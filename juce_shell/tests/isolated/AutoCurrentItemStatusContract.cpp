#include "../../src/measure/AutoCurrentItemStatus.h"
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>
using namespace hypha::measure_face::current_item;

static void check (bool ok, const char* reason)
{
    if (! ok) { std::cerr << reason << '\n'; std::exit (1); }
}
int main()
{
    const BodyKey native {1,2,10,11,7,8};
    const StatusInput first {Item::Gain,native,20,42,9,Tone{1016.,-1200}};
    const ExpectedInput initial {native,20,42,9,Phase::active,VisibleMode::autoMeasure};
    const auto measured = activeLine (first,initial);
    check (measured && measured->tone && measured->tone->programHz == 1016.
        && measured->tone->stimulusCentiDbfs == -1200, "compiled input tone");
    check (std::string_view (measured->name->en) == u8"Level × frequency"
        && std::string_view (measured->name->ja) == u8"レベル×周波数", "current EN/JA");
    for (auto phase : {Phase::pending,Phase::stopped,Phase::complete,Phase::unknown})
    {
        auto expected = initial; expected.phase = phase;
        check (! activeLine (first,expected), "not an active body");
    }
    for (auto mode : {VisibleMode::signal,VisibleMode::sound,VisibleMode::unknown})
    {
        auto expected = initial; expected.mode = mode;
        check (! activeLine (first,expected), "not in the AUTO view");
    }
    for (auto field : { &BodyKey::pair, &BodyKey::plan, &BodyKey::nativeRun,
                         &BodyKey::take, &BodyKey::preparation, &BodyKey::clock })
    {
        auto resumed = initial; ++(resumed.native.*field); ++resumed.stamp;
        check (! activeLine (first,resumed), "old stage under same logical list/ordinal");
        auto replacement = first; replacement.native = resumed.native; replacement.stamp = resumed.stamp;
        check (bool (activeLine (replacement,resumed)), "newly observed stage");
        resumed.stamp = initial.stamp;
        check (! activeLine (first,resumed), "stale stage even with old stamp");
    }
    auto changed = initial; ++changed.ordinal;
    check (! activeLine (first,changed), "old item ordinal");
    changed = initial; ++changed.list;
    check (! activeLine (first,changed), "other logical run");
    changed = initial; ++changed.stamp;
    check (! activeLine (first,changed), "previous same-take tick");
    changed = initial; changed.stamp = 0;
    check (! activeLine (first,changed), "no fresh observation");
    auto unknown = first; unknown.native.take = 0; changed = initial; changed.native.take = 0;
    check (! activeLine (unknown,changed), "unknown stage");

    auto invalid = first;
    for (auto item : {Item::Safety,Item::Hardware,Item::Cpu,Item::count})
    {
        invalid.item = item;
        check (! activeLine (invalid,initial), "non-body or unrecognized item");
    }
    for (auto item : {Item::LowHarmonics,Item::LowModulation,Item::LowStep,Item::Sweep,Item::HistoryGain})
    {
        invalid.item = item;
        const auto displayed = activeLine (invalid,initial);
        check (displayed && ! displayed->tone && *displayed->name->en && *displayed->name->ja,
            "name retained; misleading one-number readout not shown");
    }
    invalid = first; invalid.tone->programHz = std::numeric_limits<double>::quiet_NaN();
    auto onlyName = activeLine (invalid,initial);
    check (onlyName && ! onlyName->tone, "invalid values don't erase known name");
    invalid = first; invalid.tone->stimulusCentiDbfs = 0;
    const auto zeroDb = activeLine (invalid,initial);
    check (zeroDb && zeroDb->tone && zeroDb->tone->stimulusCentiDbfs == 0, "zero is a value");
    std::cout << "current item lifecycle, exact body identity and ordinary display passed\n";
}
