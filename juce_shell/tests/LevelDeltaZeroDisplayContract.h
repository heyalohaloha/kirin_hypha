#pragma once

#include "../src/HyphaLevelValueText.h"
#include "../src/HyphaDisplayNumber.h"
#include <limits>

namespace hypha::tests::level_delta_zero_display_contract
{
template <typename Check>
void verify (Check check)
{
    using namespace observatory::level_value_text;
    const auto render = [] (double value) { return valueText (levelDeltaDisplayValue (value), 1, true); };
    for (const auto value : { -0.0, 0.0, -0.04, 0.04, -0.049, 0.049 })
        check (render (value) == "+0.0", "a live LEVEL delta rounding to zero uses +0.0");
    check (render (-0.051) == "-0.1" && render (0.051) == "+0.1"
               && render (-0.06) == "-0.1" && render (+0.06) == "+0.1",
           "LEVEL deltas outside rounded zero retain their sign");
    check (render (-0.05) == "-0.1" && render (0.05) == "+0.1"
               && render (-23.05) == "-23.1" && render (-99.95) == "-100.0",
           "LEVEL delta agrees with the explicit LU and TIME decimal midpoint policy");
    check (render (std::numeric_limits<double>::quiet_NaN()) == "---"
               && render (std::numeric_limits<double>::infinity()) == "---",
           "unmeasured LEVEL delta still shows no value");
    check (display_number::fixedAscii (39.995, 2) == "40.00"
        && display_number::fixedAscii (9.95, 1) == "10.0"
        && display_number::fixedAscii (-0.04, 1) == "0.0",
        "fixedAscii half-away and canonical zero in classic locale");
    check (display_number::withMinus ("---") == "---"
        && display_number::withMinus ("-9.0") == juce::String::fromUTF8 (u8"\u22129.0"),
        "a missing value keeps its three hyphens, a negative one gets the minus sign");
    check (display_decimal::roundedFloat (0.95f, 1) == 1.0
        && display_decimal::roundedFloat (std::nextafter (0.95f, 0.0f), 1) == 0.9,
        "float half threshold and its nearest lower neighbor are distinct");
    check (valueText (-0.04, 1, true) == "+0.0" && valueText (-0.04, 1, false) == "0.0"
               && levelDeltaDisplayValue (-0.06) == -0.06,
           "a value shown as zero has one spelling; unrounded nonzero facts are unchanged");
}
}
