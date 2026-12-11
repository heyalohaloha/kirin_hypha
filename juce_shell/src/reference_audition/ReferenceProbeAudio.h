#pragma once
#include <optional>
#include <vector>
#include <juce_audio_formats/juce_audio_formats.h>
namespace hypha::reference_audition
{
    juce::String referenceProbePcmHash (const std::vector<float>&);
    struct ReferenceProbeSourceBounds { std::int64_t start, end; };
    bool readReferenceProbe (juce::AudioFormatReader&, std::int64_t sourceStart,
                             std::int64_t outputFrames, int outputRate, int channels,
                             std::vector<float>& interleaved,
                             std::optional<ReferenceProbeSourceBounds> bounds = std::nullopt);
}
