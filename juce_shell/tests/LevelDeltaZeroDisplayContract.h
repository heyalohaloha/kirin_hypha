#pragma once

#include "../src/HyphaLevelValueText.h"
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
    for (const auto value : { -0.05, 0.05 })
    {
        const auto rounded = juce::String (value, 1);
        const auto expected = rounded == "0.0" || rounded == "-0.0" ? juce::String ("+0.0")
                              : value > 0.0 ? "+" + rounded : rounded;
        check (render (value) == expected, "exact rounding boundary agrees with the one-decimal formatter");
    }
    check (render (std::numeric_limits<double>::quiet_NaN()) == "---"
               && render (std::numeric_limits<double>::infinity()) == "---",
           "unmeasured LEVEL delta still shows no value");
    check (valueText (-0.04, 1, true) == "-0.0" && levelDeltaDisplayValue (-0.06) == -0.06,
           "other formatting and unrounded nonzero facts are unchanged");
}
}
