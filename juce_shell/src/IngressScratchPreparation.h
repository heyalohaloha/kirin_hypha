#pragma once
#include <cstddef>
#include <vector>
namespace hypha
{
// Lifecycle only. feedMeasurementInput fully writes the consumed prefix; an unaccepted
// callback passes zero frames to optional analysis. Never use these retained bytes as evidence.
inline void prepareIngressScratch (std::vector<float>& values, std::size_t wanted)
{
    if (values.size() != wanted)
        values.assign (wanted, 0.0f);
}
}
