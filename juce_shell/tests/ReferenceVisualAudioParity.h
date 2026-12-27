#pragma once
#include "../src/reference_audition/ReferenceVisualAudio.h"
#include <cstring>
#include <iostream>
#include <cmath>
#include <vector>
namespace reference_visual_parity
{
// The same filter as the product, but every output row is computed from scratch: no phase
// table, no key cache, and the whole source is read at once (no page window). Any difference
// is therefore the cache or the page boundaries. The filter itself is checked against an
// independent long sinc in ReferenceConversionParityChecks.h.
inline bool uncachedAudio (juce::AudioFormatReader& reader, std::int64_t pageStart,
    int framesPerPage, int hostRate, int channels, juce::AudioBuffer<float>& output,
    juce::AudioBuffer<float>& whole)
{
    namespace src = hypha::high_quality_src;
    const auto sourceRate = static_cast<std::int64_t> (reader.sampleRate);
    if (double (sourceRate) != reader.sampleRate) return false; // every fixture here is an integer rate
    output.setSize (channels, framesPerPage, false, false, true);
    if (sourceRate == hostRate)
        return reader.read (&output, 0, framesPerPage, pageStart, true, channels > 1);
    const auto length = static_cast<int> (reader.lengthInSamples);
    whole.setSize (channels, length, false, false, true);
    if (! reader.read (&whole, 0, length, 0, true, channels > 1)) return false;
    const double ratio = double (sourceRate) / hostRate;
    const int half = src::halfTaps (ratio);
    std::vector<double> row (static_cast<size_t> (2 * half));
    for (int frame = 0; frame < framesPerPage; ++frame)
    {
        const auto position = (pageStart + frame) * sourceRate;
        const auto center = position / hostRate;
        src::weights (double (position % hostRate) / hostRate, ratio, half, row.data());
        for (int channel = 0; channel < channels; ++channel)
            output.setSample (channel, frame, static_cast<float> (src::accumulate (
                whole.getReadPointer (channel), length, center - half + 1, row.data(), 2 * half)));
    }
    return true;
}
inline void verify (juce::AudioFormatReader& reader)
{
    for (const int rate : { 44100, 48000, 88200, 96000, 47999 })
        for (const auto start : { std::int64_t (0), std::int64_t (1777),
                                 std::int64_t (reader.lengthInSamples * double (rate) / reader.sampleRate) - 17 })
        {
            juce::AudioBuffer<float> expected, actual, oldScratch, newScratch;
            require (uncachedAudio (reader, start, 8192, rate, int (reader.numChannels),
                                   expected, oldScratch), "uncached converter oracle");
            require (hypha::reference_audition::readReferenceVisualAudio (
                reader, start, 8192, rate, int (reader.numChannels), actual, newScratch),
                "bounded coefficient converter");
            for (int channel = 0; channel < actual.getNumChannels(); ++channel)
            {
                const auto* a = expected.getReadPointer (channel);
                const auto* b = actual.getReadPointer (channel);
                if (std::memcmp (a, b, 8192 * sizeof (float)) == 0) continue;
                for (int i = 0; i < 8192; ++i)
                    if (std::memcmp (a + i, b + i, sizeof (float)) != 0)
                    {
                        std::cerr << "first difference: source " << reader.sampleRate << " host " << rate
                                  << " start " << start << " channel " << channel << " sample " << i
                                  << " expected " << a[i] << " actual " << b[i] << '\n';
                        break;
                    }
                require (false, "coefficient cache preserves every PCM bit, including boundaries and cache overflow");
            }
        }
    juce::AudioBuffer<float> output, scratch;
    const int conversionRate = reader.sampleRate == 44100.0 ? 48000 : 44100;
    require (!hypha::reference_audition::readReferenceVisualAudio (
        reader, 0, 128, conversionRate, int (reader.numChannels), output, scratch,
        [] (const auto&) { return false; }), "cancelled resampling job does not publish output");
    require (!hypha::reference_audition::readReferenceVisualAudio (
        reader, -1, 128, 44100, int (reader.numChannels), output, scratch), "negative source position rejected");
    std::cout << "Reference coefficient cache: exact PCM at 5 rates, edges and >512 phases PASS\n";
}

inline void verifyOtherSources (const juce::File& root)
{
    for (const int sourceRate : { 44100, 96000 })
        for (const int channels : { 1, 2 })
        {
            const auto file = root.getNonexistentChildFile ("coefficient-oracle", ".wav", false);
            juce::AudioBuffer<float> audio (channels, 32000);
            for (int channel = 0; channel < channels; ++channel)
                for (int frame = 0; frame < audio.getNumSamples(); ++frame)
                    audio.setSample (channel, frame,
                        float (std::sin (frame * 0.123 + channel) * 0.3));
            {
                juce::WavAudioFormat format;
                auto stream = file.createOutputStream();
                std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (
                    stream.release(), sourceRate, static_cast<unsigned int> (channels), 32, {}, 0));
                require (writer && writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()),
                         "disposable coefficient oracle source");
            }
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
            require (reader != nullptr, "coefficient oracle reader");
            verify (*reader);
            reader.reset();
            require (file.deleteFile(), "coefficient oracle cleanup");
        }
}

}
