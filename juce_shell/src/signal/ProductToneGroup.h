#pragma once
#include "ProductSignalTypes.h"
#include "ProductSignalApi.h"
namespace hypha::signal_product
{
inline juce::String toneLabel (const NativeResult& v)
{
    if (v.kind == 31) return "NO QUALIFIED CONTROL";
    if (v.kind == 29) return "FLOOR " + juce::String (v.value, 2) + " dBFS";
    juce::String s (v.kind == 30 ? "THD+N " : "THD ");
    switch (v.qualifier)
    {
        case 1: s << juce::String (v.value, 2) << " dB"; break;
        case 2: s << juce::String (v.low, 2) << " ... " << juce::String (v.high, 2) << " dB"; break;
        case 3: s << "BELOW FLOOR"; break;
        case 4: s << "OUT OF RANGE"; break;
        default: return "NO QUALIFIED CONTROL";
    }
    const auto top = v.levels[0][2];
    if (top > 0 && top <= 20000.) s << " 20 Hz - " << juce::String (top / 1000., 1) << " kHz";
    if (v.kind == 30 && std::isfinite (v.measuredInput))
        s << "  FLOOR " << juce::String (v.measuredInput, 2) << " dBFS";
    return s;
}
}
