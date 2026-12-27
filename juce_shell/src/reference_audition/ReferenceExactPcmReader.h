#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>
#include <cstring>
#include <cstdint>

namespace hypha::reference_audition
{
// JUCE WAV and AIFF may zero-fill a physically short byte read and still
// return true. Scope exactness to their sample requests, never codec probing
// or compressed decoder lookahead. The reader is worker-owned.
struct ExactPcmProof { bool armed = false, failed = false; };
class ExactPcmInput final : public juce::InputStream
{
public:
    ExactPcmInput (std::unique_ptr<juce::InputStream> inputIn, std::shared_ptr<ExactPcmProof> proofIn)
        : input (std::move (inputIn)), proof (std::move (proofIn)) {}
    juce::int64 getTotalLength() override { return input->getTotalLength(); }
    bool isExhausted() override { return input->isExhausted(); }
    juce::int64 getPosition() override { return input->getPosition(); }
    bool setPosition (juce::int64 at) override
    {
        const bool ok = input->setPosition (at);
        if (proof->armed && !ok) proof->failed = true;
        return ok;
    }
    int read (void* dest, int amount) override
    {
        const int count = input->read (dest, amount);
        if (proof->armed && count != amount) proof->failed = true;
        return count;
    }
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
public:
    juce::InputStream* inputForTest() const noexcept { return input.get(); }
#endif
private:
    std::unique_ptr<juce::InputStream> input;
    std::shared_ptr<ExactPcmProof> proof;
};

class ExactPcmDecoder final : public juce::AudioFormatReader
{
public:
    ExactPcmDecoder (std::unique_ptr<juce::AudioFormatReader> decoderIn, std::shared_ptr<ExactPcmProof> proofIn,
                     bool exactBytesIn)
        : AudioFormatReader (nullptr, decoderIn->getFormatName()), decoder (std::move (decoderIn)), proof (std::move (proofIn)), exactBytes (exactBytesIn)
    {
        sampleRate = decoder->sampleRate; bitsPerSample = decoder->bitsPerSample;
        lengthInSamples = decoder->lengthInSamples; numChannels = decoder->numChannels;
        usesFloatingPointData = decoder->usesFloatingPointData; metadataValues = decoder->metadataValues;
    }
    bool readSamples (int* const* dest, int channels, int offset, juce::int64 first, int count) override
    {
        proof->failed = false; proof->armed = exactBytes; endedEarly = false;
        struct Disarm { ExactPcmProof& value; ~Disarm() { value.armed = false; } } disarm { *proof };
        const bool read = decoder->readSamples (dest, channels, offset, first, count);
        // The tracked FLAC patch returns false only for decoder failure or
        // missing declared samples; compressed byte lookahead is not armed.
        endedEarly = exactBytes ? proof->failed : (!read && count > 0 && first >= 0 && first < lengthInSamples);
        return read && !proof->failed;
    }
    bool fileEndedEarly() const noexcept { return endedEarly; }
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
    juce::InputStream* inputForTest() const noexcept { return decoder->input; }
#endif
    juce::AudioChannelSet getChannelLayout() override { return decoder->getChannelLayout(); }
private:
    std::unique_ptr<juce::AudioFormatReader> decoder;
    std::shared_ptr<ExactPcmProof> proof;
    bool exactBytes = false, endedEarly = false;
};

inline bool exactPcmEndedEarly (const juce::AudioFormatReader& reader) noexcept
{
    const auto* exact = dynamic_cast<const ExactPcmDecoder*> (&reader);
    return exact && exact->fileEndedEarly();
}

inline std::unique_ptr<juce::AudioFormatReader> exactPcmDecoder (
    std::unique_ptr<juce::AudioFormatReader> decoder, std::shared_ptr<ExactPcmProof> proof)
{
    if (!decoder) return {};
    const bool exactBytes = decoder->getFormatName() == juce::WavAudioFormat().getFormatName()
                         || decoder->getFormatName() == juce::AiffAudioFormat().getFormatName();
   #if JUCE_USE_FLAC
    const bool exactFrames = decoder->getFormatName() == juce::FlacAudioFormat().getFormatName();
   #else
    constexpr bool exactFrames = false;
   #endif
    if (exactBytes || exactFrames)
        return std::make_unique<ExactPcmDecoder> (std::move (decoder), std::move (proof), exactBytes);
    return decoder; // Codec packet reads may legitimately cross EOF.
}

inline std::unique_ptr<juce::AudioFormatReader> exactPcmReader (
    juce::AudioFormatManager& formats, std::unique_ptr<juce::InputStream> input)
{
    if (!input) return {};
    auto proof = std::make_shared<ExactPcmProof>();
    auto stream = std::make_unique<ExactPcmInput> (std::move (input), proof);
    return exactPcmDecoder (std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (std::move (stream))), proof);
}
inline std::unique_ptr<juce::AudioFormatReader> exactPcmReader (
    juce::AudioFormatManager& formats, const juce::File& file)
{
    // Identical to JUCE file admission: extension, registration order, new
    // stream per codec. Preserve the previous supported-format set.
    for (int i = 0; i < formats.getNumKnownFormats(); ++i)
        if (auto* format = formats.getKnownFormat (i); format && format->canHandleFile (file))
            if (auto input = file.createInputStream())
            {
                auto proof = std::make_shared<ExactPcmProof>();
                auto* stream = new ExactPcmInput (std::move (input), proof);
                if (auto* reader = format->createReaderFor (stream, true))
                    return exactPcmDecoder (std::unique_ptr<juce::AudioFormatReader> (reader), proof);
            }
    return {};
}
// When opening fails, recognize only a physically incomplete declared header.
// Unsupported/unrecognized files keep the established generic unreadable text.
inline bool knownIncompleteLosslessHeader (const juce::File& file)
{
    auto in = file.createInputStream();
    if (!in) return false;
    unsigned char bytes[12] {};
    const auto count = in->read (bytes, sizeof bytes);
    const auto tag = [&](const char* x, int at) {
        return at + 4 <= count && std::memcmp (bytes + at, x, 4) == 0;
    };
    const auto length = in->getTotalLength();
    if (tag ("RIFF", 0) && tag ("WAVE", 8))
    {
        const auto declared = std::uint64_t(bytes[4]) | std::uint64_t(bytes[5]) << 8
                            | std::uint64_t(bytes[6]) << 16 | std::uint64_t(bytes[7]) << 24;
        return length >= 0 && declared + 8 > std::uint64_t(length);
    }
    if (tag ("FORM", 0) && (tag ("AIFF", 8) || tag ("AIFC", 8)))
    {
        const auto declared = std::uint64_t(bytes[4]) << 24 | std::uint64_t(bytes[5]) << 16
                            | std::uint64_t(bytes[6]) << 8 | std::uint64_t(bytes[7]);
        return length >= 0 && declared + 8 > std::uint64_t(length);
    }
    if (tag ("fLaC", 0) && count >= 8 && (bytes[4] & 0x7f) == 0)
    {
        const auto declared = std::uint64_t(bytes[5]) << 16 | std::uint64_t(bytes[6]) << 8 | std::uint64_t(bytes[7]);
        return length >= 0 && declared + 8 > std::uint64_t(length);
    }
    return false;
}

}
