#include "ReferenceVisualAudio.h"
#include "../HyphaHighQualitySrcKernel.h"
#include <cmath>
#include <algorithm>
#include <limits>
#include <vector>

namespace hypha::reference_audition
{
bool readReferenceVisualAudio (juce::AudioFormatReader& reader, std::int64_t pageStart,
    int framesPerPage, int hostRate, int channels, juce::AudioBuffer<float>& output,
    juce::AudioBuffer<float>& conversionInput,
    const std::function<bool(const std::function<void()>&)>& conversionGuard, high_quality_src::PhaseTable* ownedPhases)
{
    constexpr auto maximumPosition = std::numeric_limits<std::int64_t>::max();
    if (pageStart < 0 || framesPerPage < 1 || framesPerPage > 768000 || pageStart > maximumPosition - framesPerPage
        || hostRate < 8000 || hostRate > 768000 || framesPerPage > std::max (8192, hostRate) || reader.lengthInSamples <= 0
        || !std::isfinite (reader.sampleRate) || reader.sampleRate < 8000 || reader.sampleRate > 768000
        || channels < 1 || channels > 2
        || (int (reader.numChannels) != channels && ! (reader.numChannels == 1 && channels == 2))) return false;
    // A mono reader into a two-channel buffer: JUCE's read copies channel 0 to channel 1, and
    // the converter below then computes both channels with the same taps, so L == R exactly.
    const auto sourceSampleRate = reader.sampleRate;
    const auto outputSampleRate = double (hostRate);
    const auto allFinite = [channels] (const juce::AudioBuffer<float>& audio, int frames) {
        for (int channel=0; channel<channels; ++channel)
            for (int frame=0; frame<frames; ++frame)
                if (! std::isfinite(audio.getSample(channel, frame))) return false;
        return true;
    };
    output.setSize (channels, framesPerPage, false, false, true);
    if (std::abs (sourceSampleRate - outputSampleRate) <= 0.001)
    {
        if (!reader.read (&output, 0, framesPerPage, pageStart, true, channels > 1)) return false;
        const int valid = static_cast<int>(std::clamp<std::int64_t>(reader.lengthInSamples - pageStart, 0, framesPerPage));
        if (valid < framesPerPage) output.clear(valid,framesPerPage-valid);
        return allFinite(output, framesPerPage);
    }
        const double ratio = sourceSampleRate / outputSampleRate;
        const int halfTaps = high_quality_src::halfTaps(ratio);
        const double lastPosition = static_cast<double> (pageStart + (framesPerPage - 1)) * ratio;
        // Leave room for the filter taps after converting the computation's double to an integer.
        if (lastPosition >= static_cast<double> (maximumPosition) - double(halfTaps) - 2048.0) return false;
        const auto sourceIntegerRate = static_cast<std::int64_t> (sourceSampleRate);
        const auto positionFor = [=] (std::int64_t outputIndex) {
            if (double(sourceIntegerRate) == sourceSampleRate)
            {
                // Rational sample coordinate: quotient/remainder avoids long-song
                // subtraction error, and exactly reuses each periodic fractional phase.
                const auto remainder = (outputIndex % hostRate) * sourceIntegerRate;
                return std::pair<std::int64_t,double> {
                    (outputIndex / hostRate) * sourceIntegerRate + remainder / hostRate,
                    double(remainder % hostRate) / hostRate };
            }
            const double position = double(outputIndex) * ratio;
            const auto center = static_cast<std::int64_t> (std::floor(position));
            return std::pair<std::int64_t,double> { center, position - double(center) };
        };
        const auto first = positionFor(pageStart);
        const auto last = positionFor(pageStart + framesPerPage - 1);
        const auto rawStart = first.first - halfTaps;
        const auto rawEnd = last.first + (last.second > 0.0 ? 1 : 0) + halfTaps + 1;
        const auto readStart = juce::jmax<std::int64_t> (0, rawStart);
        const auto readEnd = juce::jmin<std::int64_t> (reader.lengthInSamples, rawEnd);
        int readFrames = static_cast<int> (juce::jmax<std::int64_t> (0, readEnd - readStart));
        conversionInput.setSize (channels, juce::jmax (1, readFrames), false, false, true);
        conversionInput.clear();
        if (readFrames > 0 && !reader.read (&conversionInput, 0, readFrames, readStart, true, channels > 1))
            return false;
        readFrames = static_cast<int>(std::clamp<std::int64_t>(reader.lengthInSamples - readStart, 0, readFrames));
        if (!allFinite(conversionInput, readFrames)) return false;

    using Weights = std::vector<double>;
    high_quality_src::PhaseTable localPhases;
    auto& phases=ownedPhases?*ownedPhases:localPhases;
    const auto convert = [&] {
        phases.prepare(sourceSampleRate,hostRate,halfTaps);
        Weights uncached (static_cast<size_t> (halfTaps)*2);
        for (int outputFrame = 0; outputFrame < framesPerPage; ++outputFrame)
        {
            const auto [center, phase] = positionFor(pageStart + outputFrame);
            if (center - halfTaps + 1 >= reader.lengthInSamples)
            {
                for (int channel = 0; channel < channels; ++channel) output.setSample (channel, outputFrame, 0.0f);
                continue; // The original tap loop has no source sample here and outputs exact zero.
            }
            const auto remainder=double(sourceIntegerRate)==sourceSampleRate
                ? static_cast<std::uint64_t>(((pageStart+outputFrame)%hostRate)*sourceIntegerRate%hostRate) : 0u;
            const auto* weights=phases.at(remainder,phase,uncached.data());
            for (int channel = 0; channel < channels; ++channel)
                output.setSample (channel, outputFrame, static_cast<float> (high_quality_src::accumulate(
                    conversionInput.getReadPointer(channel),readFrames,center-halfTaps+1-readStart,weights,2*halfTaps)));
        }
    };
    if (conversionGuard) return conversionGuard (convert) && allFinite(output, framesPerPage);
    convert(); return allFinite(output, framesPerPage);
}
}
