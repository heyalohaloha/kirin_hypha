#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace hypha::reference_audition
{
// Only the platform MP3/AAC container paths use estimated EOF counting.
// This is an existing local decoder, not a new platform reader.
inline bool estimatedLossyFile(const juce::File& file)
{
    return file.hasFileExtension("mp3;aac;m4a;adts");
}
inline std::int64_t countingLengthLimit(const juce::AudioFormatReader& reader)
{
    constexpr std::int64_t maximumSongFrames = 9'007'199'254'740'991; // existing RuntimeAudioFacts integer limit
    if (reader.lengthInSamples < 0 || reader.lengthInSamples > maximumSongFrames
        || !std::isfinite(reader.sampleRate) || reader.sampleRate < 8000 || reader.sampleRate > 768000) return -1;
    const auto extra = static_cast<std::int64_t>(std::ceil(reader.sampleRate*10.0));
    const auto estimate = reader.lengthInSamples;
    return estimate > (maximumSongFrames-extra)/2 ? maximumSongFrames : estimate*2+extra;
}
inline int actualFramesRead(const juce::AudioFormatReader& reader, std::int64_t first, int requested)
{
    return static_cast<int>(std::clamp<std::int64_t>(reader.lengthInSamples-first,0,requested));
}
// Known verified file, registration/remeasurement worker only. The decoder
// itself shrinks the published length at actual EOF. Count real decoded zero
// samples as data. Never guess length from amplitude or packet duration.
inline std::optional<std::int64_t> countDecodedFrames(juce::AudioFormatReader& reader)
{
    const auto limit=countingLengthLimit(reader);
    if (limit<=0 || reader.numChannels < 1 || reader.numChannels > 2) return {};
    reader.lengthInSamples=limit;
    juce::AudioBuffer<float> input(static_cast<int>(reader.numChannels),4096);
    std::int64_t first=0;
    while(first < reader.lengthInSamples)
    {
        const int request=static_cast<int>(std::min<std::int64_t>(4096,reader.lengthInSamples-first));
        if (!reader.read(&input,0,request,first,true,reader.numChannels==2)) return {};
        const auto count=actualFramesRead(reader,first,request);
        if (count==0) break;
        for (int c=0;c<input.getNumChannels();++c) for(int n=0;n<count;++n)
            if (!std::isfinite(input.getSample(c,n))) return {};
        first+=count;
    }
    if (reader.lengthInSamples>=limit || first != reader.lengthInSamples || first<=0) return {};
    return first;
}
}
