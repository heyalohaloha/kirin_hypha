#include "ReferenceProbeAudio.h"
#include "../HyphaHighQualitySrcKernel.h"
#include <cmath>
#include <algorithm>
#include <cstring>
#include <limits>
#include <juce_cryptography/juce_cryptography.h>
namespace hypha::reference_audition
{

        juce::String referenceProbePcmHash (const std::vector<float>& samples)
        {
            juce::MemoryBlock canonical (samples.size() * sizeof (float), true);
            auto* output = static_cast<std::uint8_t*> (canonical.getData());
            for (size_t index = 0; index < samples.size(); ++index)
            {
                const float normalized = samples[index] == 0.0f ? 0.0f : samples[index];
                std::uint32_t bits = 0;
                std::memcpy (&bits, &normalized, sizeof (bits));
                output[index * 4] = static_cast<std::uint8_t> (bits & 0xffu);
                output[index * 4 + 1] = static_cast<std::uint8_t> ((bits >> 8u) & 0xffu);
                output[index * 4 + 2] = static_cast<std::uint8_t> ((bits >> 16u) & 0xffu);
                output[index * 4 + 3] = static_cast<std::uint8_t> ((bits >> 24u) & 0xffu);
            }
            return juce::SHA256 (canonical).toHexString();
        }

        bool readReferenceProbe (juce::AudioFormatReader& reader, std::int64_t sourceStart,
                          std::int64_t outputFrames, int outputRate, int channels,
                          std::vector<float>& interleaved,
                          std::optional<ReferenceProbeSourceBounds> bounds)
        {
            const auto begin = bounds ? bounds->start : 0;
            const auto end = bounds ? bounds->end : reader.lengthInSamples;
            if (begin < 0 || end > reader.lengthInSamples || begin >= end
                || sourceStart < begin || sourceStart >= end)
                return false;
            if ((static_cast<int> (reader.numChannels) != channels && ! (reader.numChannels == 1 && channels == 2)) || channels < 1 || channels > 2
                || outputFrames < 1 || outputFrames > 3072000 || sourceStart < 0
                || outputRate < 8000 || outputRate > 768000
                || !std::isfinite (reader.sampleRate) || reader.sampleRate < 8000
                || reader.sampleRate > 768000
                || static_cast<long double> (outputFrames - 1) * reader.sampleRate / outputRate
                    >= static_cast<long double> (end - sourceStart))
                return false;
            if (std::abs (reader.sampleRate - outputRate) <= 0.001)
            {
                if (outputFrames > end - sourceStart
                    || outputFrames > std::numeric_limits<int>::max())
                    return false;
                juce::AudioBuffer<float> exact (channels, static_cast<int> (outputFrames));
                if (! reader.read (&exact, 0, static_cast<int> (outputFrames), sourceStart,
                                   true, channels > 1) || outputFrames > reader.lengthInSamples - sourceStart)
                    return false;
                interleaved.resize (static_cast<size_t> (outputFrames * channels));
                for (std::int64_t frame = 0; frame < outputFrames; ++frame)
                    for (int channel = 0; channel < channels; ++channel)
                    {
                        const auto sample=exact.getSample(channel,static_cast<int>(frame));
                        if(!std::isfinite(sample))return false;
                        interleaved[static_cast<size_t>(frame*channels+channel)]=sample;
                    }
                return true;
            }
            const auto ratio = reader.sampleRate / outputRate;
            const int sincHalfTaps=high_quality_src::halfTaps(ratio);
            if (sourceStart > std::numeric_limits<std::int64_t>::max()-sincHalfTaps-1
                || static_cast<long double>(sourceStart)+static_cast<long double>(outputFrames-1)*ratio
                    >= static_cast<long double>(std::numeric_limits<std::int64_t>::max()-sincHalfTaps-1))
                return false;
            const auto rawStart = sourceStart - sincHalfTaps;
            const auto desired = static_cast<std::int64_t> (std::ceil (
                static_cast<double> (outputFrames - 1) * ratio)) + sincHalfTaps + 1;
            // Bounds restrict the requested output, not real neighboring file samples.
            const auto readStart = juce::jmax<std::int64_t> (0, rawStart);
            const auto readEnd = sourceStart + juce::jmin<std::int64_t> (reader.lengthInSamples - sourceStart, desired);
            const auto readFrames64 = juce::jmax<std::int64_t> (0, readEnd - readStart);
            if (readFrames64 < 1 || readFrames64 > std::numeric_limits<int>::max())
                return false;
            auto readFrames = static_cast<int> (readFrames64);
            juce::AudioBuffer<float> input (channels, readFrames);
            if (! reader.read (&input, 0, readFrames, readStart, true, channels > 1))
                return false;
            if (static_cast<long double>(outputFrames-1)*reader.sampleRate/outputRate
                >= static_cast<long double>(reader.lengthInSamples-sourceStart)) return false;
            readFrames=static_cast<int>(std::clamp<std::int64_t>(reader.lengthInSamples-readStart,0,readFrames));
            if (readFrames <= 0) return false;
            interleaved.assign (static_cast<size_t> (outputFrames * channels), 0.0f);
            high_quality_src::PhaseTable phases;
            phases.prepare(reader.sampleRate,outputRate,sincHalfTaps);
            std::vector<double> uncached(static_cast<size_t>(2*sincHalfTaps));
            const auto sourceRate=static_cast<std::int64_t>(reader.sampleRate);
            const bool integral=double(sourceRate)==reader.sampleRate;
            for(int c=0;c<channels;++c)for(int i=0;i<readFrames;++i)
                if(!std::isfinite(input.getSample(c,i)))return false;
            for (std::int64_t outputFrame = 0; outputFrame < outputFrames; ++outputFrame)
            {
                const auto product=integral?(outputFrame%outputRate)*sourceRate:0;
                const auto position=double(outputFrame)*ratio;
                const auto center=sourceStart+(integral?(outputFrame/outputRate)*sourceRate+product/outputRate:
                    static_cast<std::int64_t>(std::floor(position)));
                const auto remainder=integral?static_cast<std::uint64_t>(product%outputRate):0u;
                const double phase=integral?double(remainder)/outputRate:position-std::floor(position);
                const auto* weights=phases.at(remainder,phase,uncached.data());
                for(int channel=0;channel<channels;++channel){
                    const double weighted=high_quality_src::accumulate(input.getReadPointer(channel),readFrames,
                        center-sincHalfTaps+1-readStart,weights,2*sincHalfTaps);
                    if(!std::isfinite(weighted)||std::abs(weighted)>std::numeric_limits<float>::max())return false;
                    interleaved[static_cast<size_t>(outputFrame*channels+channel)]=static_cast<float>(weighted);
                }
            }
            return true;
        }
}
