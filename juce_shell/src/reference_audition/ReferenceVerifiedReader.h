#pragma once
#include "ReferenceSourceRevisionService.h"
#include "ReferenceExactPcmReader.h"

namespace hypha::reference_audition::revision_detail
{
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER) || defined(KIRIN_HYPHA_TEST_WALL_CLOCK)
inline std::atomic<void (*) (const RuntimeSource&)> sourceReaderOpenHookForTest { nullptr };
#endif
// Some codecs pad a short input read with zeros and still report success. Keep
// the chunk verdict at the reader boundary, for playback, analysis and Blind.
class VerifiedReader final : public juce::AudioFormatReader
{
public:
    VerifiedReader (juce::AudioFormatManager& formatsIn, std::unique_ptr<juce::AudioFormatReader> reader,
                    std::shared_ptr<VerifiedInput> inputIn, std::shared_ptr<void> ownerIn, const RuntimeSource& sourceIn,
                    std::int64_t actualLength = -1)
        : AudioFormatReader (nullptr, reader->getFormatName()), formats (formatsIn), decoder (std::move (reader)),
          verifiedInput (std::move (inputIn)), owner (std::move (ownerIn)), source (sourceIn)
    {
        sampleRate = decoder->sampleRate; bitsPerSample = decoder->bitsPerSample;
        declaredLength = decoder->lengthInSamples;
        if (actualLength > 0) decoder->lengthInSamples = actualLength;
        lengthInSamples = decoder->lengthInSamples; numChannels = decoder->numChannels;
        usesFloatingPointData = decoder->usesFloatingPointData; metadataValues = decoder->metadataValues;
    }
   #if JUCE_MAC
    // Bound to a non-RT refill call, not the decoder: a staged decoder can
    // move between banks without retaining the previous bank's stop token.
    class RefillScope
    {
    public:
        RefillScope (const std::atomic<bool>* stop, const std::atomic<std::uint64_t>& retired, std::uint64_t open)
            : previous (active), cancellation (stop), retiredGeneration (retired), generation (open) { active = this; }
        ~RefillScope() { active = previous; }
        RefillScope (const RefillScope&) = delete;
        RefillScope& operator= (const RefillScope&) = delete;
        static bool stopped()
        { return active && active->cancellation && (active->cancellation->load() || active->retiredGeneration.load() == active->generation); }
        static DeviceIO* reader (const juce::String& path)
        {
            if (!active || !active->cancellation || DeviceIO::forPath (juce::File (path))) return nullptr;
            if (!active->io)
                active->io = std::make_unique<DeviceIO> (path, DeviceIO::Clock::time_point::max(),
                                                         *active->cancellation, &active->retiredGeneration, active->generation);
            return active->io.get();
        }
    private:
        inline static thread_local RefillScope* active = nullptr;
        RefillScope* previous;
        const std::atomic<bool>* cancellation;
        const std::atomic<std::uint64_t>& retiredGeneration;
        std::uint64_t generation;
        std::unique_ptr<DeviceIO> io;
    };
   #endif
    bool readSamples (int* const* destination, int channels, int offset, juce::int64 start, int frames) override
    {
       #if JUCE_MAC
        if (RefillScope::stopped()) return false;
        auto io = verifiedInput->standbyInput ? verifiedInput->standbyInput() : nullptr;
        std::optional<DeviceIO::Binding> binding;
        if (io) binding.emplace (*io);
        else if (auto* refill = RefillScope::reader (source.absolutePath)) binding.emplace (*refill);
       #endif
        if (needsReopen && !reopen()) { ++failedReads; return false; }
        const bool read = decoder->readSamples (destination, channels, offset, start, frames);
        if (verifiedInput->takeReadFailure())
        { needsReopen = true; ++failedReads; service().requestAudit (source); return false; }
        if (read) lengthInSamples = std::min (lengthInSamples, decoder->lengthInSamples);
        needsReopen = !read; if (!read) ++failedReads; return read;
    }
    std::uint64_t failedReadCount() const noexcept { return failedReads; }
    juce::AudioChannelSet getChannelLayout() override
    { return decoder ? decoder->getChannelLayout() : AudioFormatReader::getChannelLayout(); }
private:
    bool reopen()
    {
        decoder.reset();
        verifiedInput->takeReadFailure();
        if (!verifiedInput->restart()) { verifiedInput->takeReadFailure(); service().requestAudit (source); return false; }
        decoder = exactPcmReader (formats, std::make_unique<SharedInput> (verifiedInput, owner));
        const bool failed = verifiedInput->takeReadFailure();
        if (failed) service().requestAudit (source);
        if (!decoder || failed || std::abs (decoder->sampleRate - sampleRate) > 0.001 || decoder->numChannels != numChannels
            || decoder->lengthInSamples != declaredLength || decoder->bitsPerSample != bitsPerSample
            || decoder->usesFloatingPointData != usesFloatingPointData) return false;
        decoder->lengthInSamples = lengthInSamples; // verified actual EOF may be above the initial estimate
        needsReopen = false; return true;
    }
    juce::AudioFormatManager& formats;
    std::unique_ptr<juce::AudioFormatReader> decoder;
    std::shared_ptr<VerifiedInput> verifiedInput;
    std::shared_ptr<void> owner;
    RuntimeSource source;
    juce::int64 declaredLength = 0;
    bool needsReopen = false;
    std::uint64_t failedReads = 0;
};
inline std::unique_ptr<juce::AudioFormatReader> sourceReader (juce::AudioFormatManager& formats,
    std::unique_ptr<juce::InputStream> stream, const RuntimeSource& source, juce::String* failure = nullptr,
    std::int64_t actualLength = -1)
{
    const auto* shared = dynamic_cast<SharedInput*> (stream.get());
    auto verified = shared ? std::dynamic_pointer_cast<VerifiedInput> (shared->sharedStream()) : nullptr;
    auto owner = shared ? shared->lifetime() : std::shared_ptr<void> {};
#if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER) || defined(KIRIN_HYPHA_TEST_WALL_CLOCK)
    if (verified) if (auto hook = sourceReaderOpenHookForTest.load()) hook (source);
#endif
    auto reader = exactPcmReader (formats, std::move (stream));
    const bool refused = verified && verified->takeReadFailure();
    if (refused) service().requestAudit (source);
    if (!reader || refused)
    {
        if (failure) *failure = refused ? "reference_source_revalidating" : "reference_source_decode_failed";
        return {};
    }
    if (actualLength <= 0 && source.decodedSampleFrames > 0 && source.decodedForSha256.isNotEmpty() && source.decodedForSha256 == source.sourceFileSha256)
        actualLength = source.decodedSampleFrames;
    if (!verified) {
        if (actualLength > 0) reader->lengthInSamples = actualLength;
        return reader;
    }
    return std::make_unique<VerifiedReader> (formats, std::move (reader), std::move (verified), std::move (owner), source, actualLength);
}
inline std::unique_ptr<juce::AudioFormatReader> snapshotReader (juce::AudioFormatManager& formats, const RuntimeSource& source,
                                                             juce::String* failure = nullptr)
{
    const auto snapshot = snapshotFor(source);
    if (auto file = snapshot->open())
        return sourceReader(formats,std::make_unique<SharedInput>(std::move(file),snapshot),source,failure,
            snapshot->actualDecodedFrames().value_or(-1));
    return sourceReader(formats,std::make_unique<juce::MemoryInputStream>(nullptr,0,false),source,failure);
}
}
