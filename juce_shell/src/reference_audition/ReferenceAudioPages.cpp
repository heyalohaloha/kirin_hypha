#include "ReferenceVisualAudio.h"
#include "../HyphaThreadName.h"
#include "../HyphaHighQualitySrcKernel.h"
#include "ReferenceVerifiedReader.h"
#include "ReferencePinnedSource.h"
#include "ReferenceAudioPages.h"
#include "ReferenceTestCommitObserver.h"

#include "ReferenceRuntimeV2Source.h"
#include <algorithm>
#include <cmath>
#include <limits>
namespace hypha::reference_audition
{
    static_assert (std::atomic<std::uint8_t>::is_always_lock_free);
    static_assert (std::atomic<std::int64_t>::is_always_lock_free);
    static_assert (std::atomic<std::uint64_t>::is_always_lock_free);
    static_assert (std::atomic<float>::is_always_lock_free);
#include "ReferenceAudioPageRevisionHelpers.h"

    AudioPages::DecoderPayload::DecoderPayload()
    {
        formats.registerBasicFormats();
    }

    AudioPages::AudioPages (ServiceMode mode, bool cancellableVersionRefillIn)
        : juce::Thread ("Reference audio refill"), serviceMode (mode), cancellableVersionRefill (cancellableVersionRefillIn)
    {}

    AudioPages::~AudioPages()
    {
        cancelRefillForShutdown();
        // Join outside readerLock; the refill may currently own it while decoding.
        signalThreadShouldExit();
        notify();
        stopThread (-1);
        close();
    }

    void AudioPages::run()
    { ::hypha::nameThisThread ("hypha-ref-page");
        while (!threadShouldExit())
        {
            serviceOnce();
            wait (openState.load (std::memory_order_acquire) && ! quiet.load (std::memory_order_acquire) ? 10 : -1);
        }
    }

    juce::String AudioPages::open (const SourceReceipt& receipt,
                                   double hostSampleRate, int hostChannels)
    {
        const juce::ScopedLock lock (readerLock);
        if (! receipt.valid())
            return "source_receipt_rejected";
        auto nextReader = exactPcmReader (decode->formats, juce::File (receipt.filePath));
        if (nextReader == nullptr)
            return "source_decode_failed";
        if (estimatedLossyFile(juce::File(receipt.filePath)) && !countDecodedFrames(*nextReader))
            return "source_decode_failed";
        decode->verifySource = {}; decode->verifyReaderIdentity = {}; decode->verifySourceRejection = {}; decode->verifyReadResult = {};
        decode->sourceAuthority.reset(); decode->sourceInvalidation = nullptr; decode->initialSourceInvalidation = 0;
        decode->openedPinnedSource.reset();
        sourceRejected.store (false, std::memory_order_release);
        sourceUnavailableState.store (false, std::memory_order_release);
        sourceVerified.store (true, std::memory_order_release);
        readerIdentityValid.store (true, std::memory_order_release);
        return installReader (std::move (nextReader), hostSampleRate, hostChannels, false);
    }

    juce::String AudioPages::open (const RuntimeSource& source,
                                   double hostSampleRate, int hostChannels,
                                   bool sampleRateConversionApproved,
                                   std::function<bool (RuntimeFileRevision&)> sourceCheck,
                                   std::unique_ptr<juce::InputStream> input,
                                   std::function<bool()> readerCheck,
                                   std::function<bool()> rejectionCheck,
                                   std::shared_ptr<void> authority,
                                   const std::atomic<std::uint64_t>* invalidation,
                                   std::uint64_t initialInvalidation, std::function<bool()> readCheck,
                                   std::int64_t firstPosition, std::int64_t actualLength)
    {
        const juce::ScopedLock lock (readerLock);
        if ((invalidation != nullptr) != static_cast<bool> (authority)) return "runtime_format_invalid";
        juce::String readerFailure;
        if (! input && ! juce::File (source.absolutePath).existsAsFile())
            return "reference_source_open_failed";
        auto nextReader = input ? revision_detail::sourceReader (decode->formats, std::move (input), source, &readerFailure, actualLength)
            : exactPcmReader (decode->formats, juce::File (source.absolutePath));
        if (nextReader == nullptr)
            return readerFailure.isNotEmpty() ? readerFailure : "reference_source_decode_failed";
        if (actualLength <= 0 && source.decodedSampleFrames > 0 && source.decodedForSha256.isNotEmpty() && source.decodedForSha256 == source.sourceFileSha256)
            nextReader->lengthInSamples = source.decodedSampleFrames;
        decode->verifySource = std::move (sourceCheck); decode->verifyReaderIdentity = std::move (readerCheck);
        decode->verifySourceRejection = std::move (rejectionCheck); decode->verifyReadResult = std::move (readCheck);
        decode->sourceAuthority = std::move (authority); decode->sourceInvalidation = invalidation;
        decode->initialSourceInvalidation = initialInvalidation;
        sourceRejected.store (false, std::memory_order_release);
        sourceUnavailableState.store (false, std::memory_order_release);
        readerIdentityValid.store (!decode->verifyReaderIdentity || decode->verifyReaderIdentity(), std::memory_order_release);
        RuntimeFileRevision revision;
        const bool verified = !decode->verifySource || decode->verifySource (revision);
        const bool rejected = decode->verifySourceRejection && decode->verifySourceRejection();
        if (rejected) sourceRejected.store (true, std::memory_order_release);
        sourceVerified.store (verified && !rejected, std::memory_order_release);
        sourceUnavailableState.store (sourceFailure (decode->sourceInvalidation, decode->initialSourceInvalidation), std::memory_order_release);
        decode->openedPinnedSource.reset();
        return installReader (std::move (nextReader), hostSampleRate, hostChannels,
                              sampleRateConversionApproved, firstPosition);
    }

    juce::String AudioPages::installReaderForTest (
        std::unique_ptr<juce::AudioFormatReader> nextReader,
        double hostSampleRate, int hostChannels, bool sampleRateConversionApproved)
    {
        const juce::ScopedLock lock (readerLock);
        decode->verifySource = {}; decode->verifyReaderIdentity = {}; decode->verifySourceRejection = {}; decode->verifyReadResult = {};
        decode->sourceAuthority.reset(); decode->sourceInvalidation = nullptr; decode->initialSourceInvalidation = 0;
        decode->openedPinnedSource.reset();
        sourceRejected.store (false, std::memory_order_release);
        sourceUnavailableState.store (false, std::memory_order_release);
        sourceVerified.store (true, std::memory_order_release);
        readerIdentityValid.store (true, std::memory_order_release);
        return installReader (std::move (nextReader), hostSampleRate, hostChannels,
                              sampleRateConversionApproved);
    }

    juce::String AudioPages::installReader (
        std::unique_ptr<juce::AudioFormatReader> nextReader,
        double hostSampleRate, int hostChannels, bool sampleRateConversionApproved, std::int64_t firstPosition)
    {
        const juce::ScopedLock lock (readerLock);
        openState.store (false, std::memory_order_release);
        if (! retirePages())
            return "runtime_busy";
        decode->reader.reset();
        decode->openedAtGeneration = 0;
        requiredReadFailures.store (0, std::memory_order_release);
        sourceLength = 0;
        sourceChannels = 0;
        fileChannels = 0;
        setPinnedCue (0, 0, false);
        const auto supportedRate = [] (double rate) noexcept {
            return std::isfinite (rate) && rate >= 8'000.0 && rate <= 768'000.0;
        };
        if (nextReader == nullptr || !supportedRate (hostSampleRate) || !supportedRate (nextReader->sampleRate)
            || (hostChannels != 1 && hostChannels != 2))
            return "runtime_format_invalid";
        const bool rateDiffers = std::abs (nextReader->sampleRate - hostSampleRate) > 0.001;
        if (rateDiffers && ! sampleRateConversionApproved)
            return "sample_rate_unsupported";
        // A mono file on a stereo track plays its one channel on both sides (the reader copies it,
        // off the Audio Thread). Stereo on a mono track would need a downmix that changes the
        // sound, so it stays refused.
        const auto readerChannels = static_cast<int> (nextReader->numChannels);
        if (readerChannels != hostChannels && ! (readerChannels == 1 && hostChannels == 2))
            return "channel_layout_unsupported";
        if (nextReader->lengthInSamples <= 0)
            return "reference_source_empty";
        const auto nextLength = hostLength(nextReader->lengthInSamples, nextReader->sampleRate, hostSampleRate);
        if (nextLength <= 0)
            return "reference_source_length_unsupported";

        const auto nextPageFrames = juce::jmax (8'192, static_cast<int> (std::ceil (hostSampleRate)));
        for (auto& page : pages)
        {
            if (page.audio.getNumChannels() != hostChannels
                || page.audio.getNumSamples() != nextPageFrames)
                page.audio.setSize (hostChannels, nextPageFrames, false, true, false);
            page.audio.clear();
            page.state.store (empty, std::memory_order_release);
        }
        pageFrames = nextPageFrames;
        sourceChannels = hostChannels;
        fileChannels = readerChannels;
        decode->sourceSampleRate = nextReader->sampleRate;
        decode->outputSampleRate = hostSampleRate;
        decode->sampleRateConversion = rateDiffers;
        sourceLength = static_cast<std::int64_t> (nextLength);
        decode->reader = std::move (nextReader);
        decode->openedAtGeneration = activeGeneration.fetch_add (1, std::memory_order_acq_rel) + 1;
        // A chosen Cue opens at its own head: that page and the next decode here, the rest in the refill.
        requestedPosition.store (juce::jmax<std::int64_t> (0, firstPosition), std::memory_order_release);
        servicePages (firstPosition >= 0 ? 2 : pageCount);
        if (sourceLength.load (std::memory_order_acquire) <= 0) { close(); return "reference_source_empty"; }
        if (serviceMode == ServiceMode::background && !isThreadRunning()
            && !startThread (juce::Thread::Priority::normal))
        {
            close();
            return "runtime_busy";
        }
        openState.store (true, std::memory_order_release);
        notify();
        return {};
    }

    void AudioPages::close()
    {
        const juce::ScopedLock lock (readerLock);
        openState.store (false, std::memory_order_release);
        decode->verifySource = {}; decode->verifyReaderIdentity = {}; decode->verifySourceRejection = {}; decode->verifyReadResult = {};
        decode->sourceAuthority.reset(); decode->sourceInvalidation = nullptr; decode->initialSourceInvalidation = 0;
        decode->openedPinnedSource.reset();
        sourceRejected.store (false, std::memory_order_release);
        sourceUnavailableState.store (false, std::memory_order_release);
        sourceVerified.store (true, std::memory_order_release);
        readerIdentityValid.store (true, std::memory_order_release);
        activeGeneration.fetch_add (1, std::memory_order_acq_rel);
        requiredReadFailures.store (0, std::memory_order_release);
        if (retirePages())
        {
            decode->reader.reset();
            decode->openedAtGeneration = 0;
            decode->conversionInput.setSize (0, 0);
            sourceLength = 0;
            sourceChannels = 0;
            fileChannels = 0;
            decode->sourceSampleRate = 0.0;
            decode->outputSampleRate = 0.0;
            decode->sampleRateConversion = false;
            setPinnedCue (0, 0, false);
        }
    }

    AudioPages::Retirement AudioPages::tryRetireVersion (std::uint64_t generation)
    {
        const juce::ScopedTryLock lock (readerLock);
        if (!lock.isLocked()) return Retirement::busy;
        if (openGeneration() != generation) return Retirement::stale;
        openState.store (false, std::memory_order_release);
        retiringVersion = true;
        if (!tryRetirePages (1)) return Retirement::busy;
        for (auto& page : pages)
        {
            page.authority.reset();
            page.invalidation = nullptr;
        }
        close(); // All cells are empty, refill excluded. Only now advance the generation.
        retiringVersion = false;
        return Retirement::released;
    }

    bool AudioPages::tryRetirePages (int attempts)
    {
        for (auto& page : pages)
        {
            bool retired = false;
            for (int attempt = 0; attempt < attempts && ! retired; ++attempt)
            {
                auto state = page.state.load (std::memory_order_acquire);
                if (state == empty)
                {
                    retired = true;
                    break;
                }
                if (state == ready
                    && page.state.compare_exchange_strong (
                        state, empty, std::memory_order_acq_rel))
                {
                    retired = true;
                    break;
                }
                if (attempts > 1) juce::Thread::sleep (1);
            }
            if (! retired)
                return false;
        }
        return true;
    }

    void AudioPages::service()
    {
        // Controllers keep draining A capture and processing commands even when
        // B's reader is stalled. Only explicit manual-test mode decodes here.
        if (serviceMode != ServiceMode::background) serviceOnce();
        else if (! quiet.load (std::memory_order_acquire)) notify();  // 静かな間は起こさない
    }

    void AudioPages::servicePages (size_t pageLimit)
    {
        KIRIN_REFERENCE_STAGE_FOR_TEST (this, "page_service_reader_lock");
        const juce::ScopedLock lock (readerLock);
        KIRIN_REFERENCE_STAGE_FOR_TEST (this, "page_service_reader_acquired");
        const auto framesPerPage = pageFrames.load (std::memory_order_acquire);
        const auto generation = activeGeneration.load (std::memory_order_acquire);
        if (retiringVersion || decode->reader == nullptr || framesPerPage <= 0
            || refillShutdown.load (std::memory_order_acquire) || normalReadSuspended (generation))
            return;
       #if JUCE_MAC
        const auto* owner = decode->openedPinnedSource.get();
        revision_detail::VerifiedReader::RefillScope refill (cancellableVersionRefill && owner && !owner->hasPrivateCopy()
            ? &refillShutdown : nullptr, refillRetiredOpen, generation);
       #endif
        const bool readerValid = !decode->verifyReaderIdentity || decode->verifyReaderIdentity();
        readerIdentityValid.store (readerValid, std::memory_order_release);
        RuntimeFileRevision revision;
        const bool verified = readerValid && (!decode->verifySource || decode->verifySource (revision));
        const bool rejected = decode->verifySourceRejection && decode->verifySourceRejection();
        if (rejected) sourceRejected.store (true, std::memory_order_release);
        sourceVerified.store (verified && !rejected, std::memory_order_release);
        sourceUnavailableState.store (sourceFailure (decode->sourceInvalidation, decode->initialSourceInvalidation), std::memory_order_release);
        if (!verified || rejected)
        {
            if (!rejected) { requiredReadFailures.store (0, std::memory_order_release); failedPageStart.store (-1, std::memory_order_release); }
            return;
        }
        const auto position = juce::jmax<std::int64_t> (
            0, requestedPosition.load (std::memory_order_acquire));
        const auto current = (position / framesPerPage) * framesPerPage;
        const auto length = sourceLength.load (std::memory_order_acquire);
        std::array<std::int64_t, pageCount> protectedStarts {};
        size_t protectedCount = 0;
        const auto protect = [&] (std::int64_t start)
        {
            if (start < 0 || start >= length)
                return;
            for (size_t index = 0; index < protectedCount; ++index)
                if (protectedStarts[index] == start)
                    return;
            if (protectedCount < protectedStarts.size())
                protectedStarts[protectedCount++] = start;
        };
        protect (current);
        if (current < length && length - current > framesPerPage)
            protect (current + framesPerPage);
        // A 16,384-frame song-start check can span three 8–16 kHz pages.
        // Refill that interior/far range rather than leaving readiness blocked.
        if (framesPerPage < 16'384 && current < length && length - current > 2LL * framesPerPage)
            protect (current + 2LL * framesPerPage);
        protect (current - framesPerPage);
        {
            const juce::ScopedLock lockCue (cueLock);
            if (pinnedCueLoops)
            {
                protect ((pinnedCueStart / framesPerPage) * framesPerPage);
                protect (((pinnedCueEnd - 1) / framesPerPage) * framesPerPage);
            }
        }
        KIRIN_REFERENCE_STAGE_FOR_TEST (this, "page_fill");
        for (size_t index = 0; index < protectedCount && index < pageLimit; ++index)
        {
            if (normalReadSuspended (generation) || refillShutdown.load (std::memory_order_acquire)) break;
            fill (protectedStarts[index], protectedStarts, protectedCount, generation);
        }
        KIRIN_REFERENCE_STAGE_FOR_TEST (this, "page_service_done");
    }

    bool AudioPages::fill (
        std::int64_t pageStart,
        const std::array<std::int64_t, pageCount>& protectedStarts,
        size_t protectedCount, std::uint64_t generation)
    {
        const auto framesPerPage = pageFrames.load (std::memory_order_acquire);
        const auto channels = sourceChannels.load (std::memory_order_acquire);
        const auto length = sourceLength.load (std::memory_order_acquire);
        if (pageStart < 0 || pageStart >= length)
            return false;
        if (containsReady (pageStart, generation))
            return true;
        RuntimeFileRevision before;
        if (decode->verifySource && !decode->verifySource (before))
        {
            sourceVerified.store (false, std::memory_order_release);
            if (decode->verifySourceRejection && decode->verifySourceRejection()) sourceRejected.store (true, std::memory_order_release);
            return false;
        }

        Page* selected = nullptr;
        for (auto& page : pages)
        {
            std::uint8_t expected = empty;
            if (page.state.compare_exchange_strong (expected, loading,
                                                    std::memory_order_acq_rel))
            {
                selected = &page;
                break;
            }
        }
        if (selected == nullptr)
        {
            struct Replacement { Page* page; std::int64_t distance; };
            std::array<Replacement, pageCount> replacements {};
            size_t count = 0;
            for (auto& page : pages)
            {
                const auto existingStart = page.start.load (std::memory_order_relaxed);
                bool protectedPage = false;
                if (page.generation.load (std::memory_order_relaxed) == generation)
                    for (size_t index = 0; index < protectedCount; ++index)
                        protectedPage = protectedPage
                            || existingStart == protectedStarts[index];
                if (protectedPage)
                    continue;
                // Keep pages near the playhead and pinned loop edges. Replace
                // stale or distant pages before those needed on the next wrap.
                auto distance = std::numeric_limits<std::int64_t>::max();
                if (page.generation.load (std::memory_order_relaxed) == generation)
                    for (size_t index = 0; index < protectedCount; ++index)
                        distance = std::min (distance, std::abs (existingStart - protectedStarts[index]));
                replacements[count++] = { &page, distance };
            }
            std::sort (replacements.begin(), replacements.begin() + count,
                       [] (const auto& a, const auto& b) { return a.distance > b.distance; });
            for (size_t index = 0; index < count; ++index)
            {
                auto& page = *replacements[index].page;
                std::uint8_t expected = ready;
                if (page.state.compare_exchange_strong (expected, loading,
                                                        std::memory_order_acq_rel))
                {
                    selected = &page;
                    break;
                }
            }
        }
        if (selected == nullptr)
            return false;

        selected->publicationSequence.fetch_add (1, std::memory_order_acq_rel);
        selected->audio.clear();
        const bool readOk = fillConverted (*selected, pageStart);
        // A retired fill supplies neither page data nor decoder failure evidence.
        const auto retired = [this, generation] { return refillShutdown.load (std::memory_order_acquire)
            || normalReadSuspended (generation) || refillRetiredOpen.load (std::memory_order_acquire) == generation; };
        const bool verifiedRead = !decode->verifyReadResult || decode->verifyReadResult();
        if (!verifiedRead && !retired()) { requiredReadFailures.store (0, std::memory_order_release); failedPageStart.store (-1, std::memory_order_release); }
        const bool stillReaderValid = !decode->verifyReaderIdentity || decode->verifyReaderIdentity();
        readerIdentityValid.store (stillReaderValid, std::memory_order_release);
        RuntimeFileRevision after;
        const bool sameVerified = stillReaderValid && (!decode->verifySource
            || (decode->verifySource (after) && sameRevision (before, after)));
        const bool rejected = decode->verifySourceRejection && decode->verifySourceRejection();
        if (rejected) sourceRejected.store (true, std::memory_order_release);
        const bool stillVerified = sameVerified && !rejected;
        sourceVerified.store (stillVerified, std::memory_order_release);
        // Capacity contention is retryable. Only actual failed reads of the
        // currently requested page count as repeated decoder failure.
        // A successful prefetch also retires earlier failure evidence for that page.
        if (!retired() && stillVerified && verifiedRead && readOk && generation == activeGeneration.load (std::memory_order_acquire)
            && failedPageStart.load (std::memory_order_acquire) == pageStart)
            requiredReadFailures.store (0, std::memory_order_release);
        const auto requested = juce::jmax<std::int64_t> (0, requestedPosition.load (std::memory_order_acquire));
        if (!retired() && stillVerified && verifiedRead && generation == activeGeneration.load (std::memory_order_acquire)
            && pageStart == (requested / framesPerPage) * framesPerPage)
        {
            if (failedPageStart.load (std::memory_order_relaxed) != pageStart)
            {
                requiredReadFailures.store (0, std::memory_order_release);
                failedPageStart.store (pageStart, std::memory_order_release);
            }
            requiredReadFailures.store (readOk ? 0u
                : std::min (3u, requiredReadFailures.load (std::memory_order_relaxed) + 1u), std::memory_order_release);
        }
        if (retired() || ! readOk || !verifiedRead || !stillVerified || generation != activeGeneration.load (std::memory_order_acquire))
        {
            selected->publicationSequence.fetch_add (1, std::memory_order_release);
            selected->state.store (empty, std::memory_order_release);
            return false;
        }
        if (const bool rejectedNow = decode->verifySourceRejection && decode->verifySourceRejection(); rejectedNow || retired())
        {
            if (rejectedNow) { sourceRejected.store (true, std::memory_order_release); sourceVerified.store (false, std::memory_order_release); }
            selected->publicationSequence.fetch_add (1, std::memory_order_release);
            selected->state.store (empty, std::memory_order_release);
            return false;
        }
        // Only a successful, still-verified read may shorten this generation.
        // Convert the decoder's actual shorter length in the same host units.
        const auto declaredHost = sourceLength.load (std::memory_order_acquire);
        const auto actualHost = hostLength(decode->reader->lengthInSamples, decode->sourceSampleRate, decode->outputSampleRate);
        if (actualHost >= 0 && actualHost < declaredHost)
            sourceLength.store (actualHost, std::memory_order_release);
        if (pageStart >= sourceLength.load (std::memory_order_acquire))
        {
            selected->publicationSequence.fetch_add (1, std::memory_order_release);
            selected->state.store (empty, std::memory_order_release);
            return false;
        }
        selected->authority = decode->sourceAuthority;
        selected->invalidation = decode->sourceInvalidation;
        selected->initialInvalidation = decode->initialSourceInvalidation;
        selected->start.store (pageStart, std::memory_order_relaxed);
        selected->generation.store (generation, std::memory_order_relaxed);
        selected->publicationSequence.fetch_add (1, std::memory_order_release);
        selected->state.store (ready, std::memory_order_release);
        KIRIN_REFERENCE_COMMIT_FOR_TEST();
        return true;
    }

    bool AudioPages::fillConverted (Page& page, std::int64_t pageStart)
    {
        const auto framesPerPage = pageFrames.load (std::memory_order_acquire);
        const auto channels = sourceChannels.load (std::memory_order_acquire);
        if (decode->reader == nullptr || decode->sourceSampleRate <= 0.0 || decode->outputSampleRate <= 0.0)
            return false;
        return readReferenceVisualAudio (*decode->reader, pageStart, framesPerPage,
            static_cast<int> (decode->outputSampleRate), channels, page.audio, decode->conversionInput, {}, &decode->conversionPhases);
    }

}
