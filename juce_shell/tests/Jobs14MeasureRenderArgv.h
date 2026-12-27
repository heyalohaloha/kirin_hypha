#pragma once
#include "AutoDeltaComparisonCalloutContract.h"
#include "FaultNoticeContract.h"
#include "AutoComparisonCurvesCases.h"
#include "AutoCurrentTerrainHintContract.h"
#include "isolated/AutoComparisonTopFiveContract.cpp"

namespace hypha::tests
{
inline int jobs14MeasureRenderArgv (int argc, char** argv)
{
    if (argc == 3 && std::string_view (argv[1]) == "--auto-comparison-curves") return auto_comparison_curves::draw (juce::File (argv[2]));
    if (argc != 2) return -1;
    const auto option = std::string_view (argv[1]);
    if (option.substr (0, 8) == "--fault-") return fault_cases::run (option);
    if (option == "--measure-current-terrain-only")
    {
        KIRIN_REQUIRE (current_terrain_hint::verify());
        return 0;
    }
    if (option == "--auto-readonly-delta-chart-only")
    {
        KIRIN_REQUIRE (auto_delta_comparison::verify());
        auto_comparison_curves::verify();
        return 0;
    }
    if (option == "--auto-readonly-top-five-only")
    {
        KIRIN_REQUIRE (measure_face::auto_comparison::ordinaryComparisonTopFiveContract());
        return 0;
    }
    return -1;
}
}
