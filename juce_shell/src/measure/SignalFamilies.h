#pragma once

#include "../signal/ProductSignalTypes.h"

// SIGNAL の左の欄に並べる種類。この版で測れる計画だけを、計画の順のまま出す（選べない種類は並べない）。
namespace hypha::measure_face
{
inline juce::StringArray offeredFamilies (const SignalSnapshot& signal)
{
    juce::StringArray names;
    for (const auto& plan : signal.plans)
        if (plan.usable() && ! plan.passive()) names.addIfNotAlreadyThere (plan.family);
    if (signal.selection.usable() && ! signal.selection.passive()) names.addIfNotAlreadyThere (signal.selection.family);
    return names;
}
}
