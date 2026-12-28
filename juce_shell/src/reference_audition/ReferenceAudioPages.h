#pragma once

#include "ReferenceSourceLoudness.h"
#include "../HyphaHighQualitySrcKernel.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include <juce_audio_formats/juce_audio_formats.h>

#include "ReferenceAuditionModel.h"

namespace hypha::reference_audition
{
    struct RuntimeSource;
    struct RuntimeFileRevision;
    class RuntimeV2SourceRepository;
    class DevicePagePreparation;
    namespace revision_detail { class PinnedSource; }

    class AudioPages final : private juce::Thread
    {
    public:
        enum class ServiceMode { background, manual };
        enum class RenderResult { invalid, waitingForPages, rendered };
        explicit AudioPages (ServiceMode = ServiceMode::background, bool cancellableVersionRefill = false);
        ~AudioPages() override;

        juce::String open (const SourceReceipt&, double hostSampleRate, int hostChannels);
        juce::String open (const RuntimeSource&, double hostSampleRate, int hostChannels,
                           bool sampleRateConversionApproved,
                           std::function<bool (RuntimeFileRevision&)> sourceCheck = {},
                           std::unique_ptr<juce::InputStream> input = {},
                           std::function<bool()> readerCheck = {},
                           std::function<bool()> rejectionCheck = {},
                           std::shared_ptr<void> authority = {},
                           const std::atomic<std::uint64_t>* invalidation = nullptr,
                           std::uint64_t initialInvalidation = 0,
                           std::function<bool()> readCheck = {},
                           std::int64_t firstPosition = -1, std::int64_t actualLength = -1);
        juce::String openPinned (std::shared_ptr<revision_detail::PinnedSource>, const RuntimeV2SourceRepository&,
                                 double hostSampleRate, int hostChannels, bool sampleRateConversionApproved,
                                 std::int64_t firstPosition = -1);
        struct OpenedPinnedSource
        {
            std::shared_ptr<const revision_detail::PinnedSource> owner;
            std::uint64_t openGeneration;
        };
        // Control worker only. Empty means no observation, not proof of an empty bank.
        std::optional<OpenedPinnedSource> tryOpenedPinnedSource() const;
        void noteReplacement (std::uint64_t open) noexcept { replacementOpen.store (open); }
        bool needsReplacement() const noexcept
        { const auto open = openGeneration(); return open != 0 && open == replacementOpen.load(); }
        struct VersionPositionView
        {
            std::int64_t length;
            std::uint64_t unavailableReason;
            bool sourceOpen, ready, persistentReadFailure;
        };
        // Control threads only: give the refill 2 ms at most, then return no view instead of waiting on it.
        std::optional<VersionPositionView> tryInspectVersionPosition (std::uint64_t generation,
                                                                    std::int64_t position) const noexcept;
        std::optional<VersionPositionView> tryRequestVersionPosition (std::uint64_t generation,
                                                                    std::int64_t position) noexcept;
        juce::String installReaderForTest (std::unique_ptr<juce::AudioFormatReader>,
                                           double hostSampleRate, int hostChannels,
                                           bool sampleRateConversionApproved = false);
        void close();
        void cancelRefillForRetiredOpen (std::uint64_t generation) noexcept { refillRetiredOpen.store (generation); }
        void cancelRefillForShutdown() noexcept { refillShutdown.store (true, std::memory_order_release); }
        enum class Retirement { busy, released, stale };
        Retirement tryRetireVersion (std::uint64_t generation);
        void suspendNormalRead (std::uint64_t generation) noexcept { suspendedNormal.store (generation); }
        void resumeNormalReadIfOwned (std::uint64_t generation) noexcept
        { suspendedNormal.compare_exchange_strong (generation, 0, std::memory_order_acq_rel); }
        bool normalReadSuspended (std::uint64_t generation) const noexcept
        { return generation != 0 && suspendedNormal.load() == generation; }

        void request (std::int64_t sourcePosition) noexcept;
        void setPinnedCue (std::int64_t cueStart, std::int64_t cueEnd,
                           bool loopEnabled) noexcept;
        void service();
        // 持ち主の役が使っていない間は、開いたままでも音源の確かめを間引く。戻す時はすぐ起こす。
        void setQuiet (bool next) noexcept
        { if (quiet.exchange (next, std::memory_order_acq_rel) != next && ! next) notify(); }
        bool readyAt (std::int64_t sourcePosition, int frames) const noexcept;
        bool render (juce::AudioBuffer<float>& destination,
                     std::int64_t sourcePosition, float linearGain) noexcept;
        bool renderCue (juce::AudioBuffer<float>& destination,
                        std::int64_t sourcePosition,
                        std::int64_t cueStart, std::int64_t cueEnd,
                        bool loopEnabled, float linearGain) noexcept;
        RenderResult renderResult (juce::AudioBuffer<float>& destination,
                                   std::int64_t sourcePosition, float linearGain) noexcept;
        // expectedGeneration: nonzero reads only the source opened at that generation, so a
        // switch that still reads the previous song never reads a later song from this bank.
        RenderResult renderCueResult (juce::AudioBuffer<float>& destination,
                                      std::int64_t sourcePosition,
                                      std::int64_t cueStart, std::int64_t cueEnd,
                                      bool loopEnabled, float linearGain,
                                      std::uint64_t expectedGeneration = 0) noexcept;
        std::uint64_t openGeneration() const noexcept { return activeGeneration.load (std::memory_order_acquire); }

       #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        using RenderCopyHook = void (*) (AudioPages&);
        static void setRenderCopyHookForTest (RenderCopyHook) noexcept;
       #endif

       #if defined(KIRIN_REFERENCE_AUDIO_PAGES_TEST_HOOK)
        using AcquireOwnershipHook = void (*) (AudioPages&);
        static void setAcquireOwnershipHookForTest (AcquireOwnershipHook) noexcept;
       #endif

        // Written by the non-RT decoder; no reader lock is needed by control service.
        bool hasPersistentReadFailure (std::int64_t position) const noexcept
        {
            const auto frames = pageFrames.load (std::memory_order_acquire);
            if (position < 0 || frames <= 0) return false;
            const auto failed = failedPageStart.load (std::memory_order_acquire);
            return failed == (position / frames) * frames
                && requiredReadFailures.load (std::memory_order_acquire) >= 3
                && failed == failedPageStart.load (std::memory_order_acquire);
        }
        bool sourceUnavailable() const noexcept
        { return sourceUnavailableState.load (std::memory_order_acquire); }
        std::uint64_t sourceFailureReason() const noexcept { return sourceUnavailableState.load (std::memory_order_acquire); }
        bool sourceInvalidated() const noexcept { return sourceRejected.load (std::memory_order_acquire); }
        bool sourceOpen() const noexcept
        { return openState.load (std::memory_order_acquire) && readerIdentityValid.load (std::memory_order_acquire)
            && !sourceRejected.load (std::memory_order_acquire); }
        std::int64_t lengthInSamples() const noexcept
        {
            return sourceLength.load (std::memory_order_acquire);
        }
        int cachedPageFrames() const noexcept
        {
            return pageFrames.load (std::memory_order_acquire);
        }
        // Channels of the opened file. A mono file on a stereo track plays on both channels.
        int sourceFileChannels() const noexcept
        {
            return fileChannels.load (std::memory_order_acquire);
        }
        // What the played copy measures above the file's own ITU-R BS.1770 loudness: a mono
        // file on both channels of a stereo track sums two equal channel powers, +10*log10(2).
        double playbackLoudnessOffsetLu() const noexcept
        {
            return playedLoudnessOffsetLu (fileChannels.load (std::memory_order_acquire),
                                           sourceChannels.load (std::memory_order_acquire));
        }

    private:
        friend class DevicePagePreparation;
        friend struct VReaderSwapFixture;
        // Version handoff only: called from a worker with an exclusive
        // private donor and the acknowledged inactive embedded destination.
        bool prepareClosedVersionRefill (std::uint64_t expected) noexcept;
        std::optional<std::uint64_t> tryStageVersionPages (AudioPages& donor, std::uint64_t expectedDestination,
            std::uint64_t expectedDonor, std::int64_t position) noexcept;
        void run() override;
        void serviceOnce() { servicePages (pageCount); }
        void servicePages (size_t pageLimit);
        enum PageState : std::uint8_t { empty, loading, ready, inUse };
        static constexpr size_t pageCount = 6;

        struct Page
        {
            std::atomic<std::uint8_t> state { empty };
            juce::AudioBuffer<float> audio;
            std::atomic<std::int64_t> start { 0 };
            std::atomic<std::uint64_t> generation { 0 };
            std::atomic<std::uint64_t> publicationSequence { 0 };
            std::shared_ptr<void> authority;
            const std::atomic<std::uint64_t>* invalidation = nullptr;
            std::uint64_t initialInvalidation = 0;
        };

        // Non-RT owner; its address, format manager and verifier stay with the decoder.
        // Reader destruction precedes format destruction even after moving the handle.
        struct DecoderPayload
        {
            DecoderPayload();
            std::function<bool (RuntimeFileRevision&)> verifySource;
            std::function<bool()> verifyReaderIdentity, verifySourceRejection, verifyReadResult;
            std::shared_ptr<void> sourceAuthority;
            std::shared_ptr<const revision_detail::PinnedSource> openedPinnedSource;
            const std::atomic<std::uint64_t>* sourceInvalidation = nullptr;
            std::uint64_t initialSourceInvalidation = 0;
            std::uint64_t openedAtGeneration = 0; // Proven origin; moving the handle does not retag the bank.
            double sourceSampleRate = 0.0, outputSampleRate = 0.0;
            bool sampleRateConversion = false;
            juce::AudioFormatManager formats;
            std::unique_ptr<juce::AudioFormatReader> reader;
            juce::AudioBuffer<float> conversionInput;
            high_quality_src::PhaseTable conversionPhases;
        };
        class DecoderOwner final
        {
        public:
            DecoderOwner() : payload (std::make_unique<DecoderPayload>()) {}
            DecoderOwner (const DecoderOwner&) = delete;
            DecoderOwner& operator= (const DecoderOwner&) = delete;
            DecoderPayload* operator->() noexcept { return payload.get(); }
            const DecoderPayload* operator->() const noexcept { return payload.get(); }

            // A future adoption must exchange owners, not destroy a displaced
            // decoder on the caller. Both complete packages stay alive.
            void exchange (DecoderOwner& other) noexcept { payload.swap (other.payload); }
        private:
            std::unique_ptr<DecoderPayload> payload;
        };

        juce::String installReader (std::unique_ptr<juce::AudioFormatReader>,
                                    double hostSampleRate, int hostChannels,
                                    bool sampleRateConversionApproved, std::int64_t firstPosition = -1);
        bool fill (std::int64_t pageStart,
                   const std::array<std::int64_t, pageCount>& protectedStarts,
                   size_t protectedCount, std::uint64_t generation);
        bool fillConverted (Page&, std::int64_t pageStart);
        Page* acquire (std::int64_t pageStart, std::uint64_t expectedGeneration) const noexcept;
        bool containsReady (std::int64_t pageStart, std::uint64_t expectedGeneration) const noexcept;
        void release (Page*) const noexcept;
        RenderResult renderRegion (juce::AudioBuffer<float>& destination,
                           std::int64_t sourcePosition,
                           std::int64_t regionStart, std::int64_t regionEnd,
                           bool loopEnabled, float linearGain, std::uint64_t expectedGeneration = 0) noexcept;
        bool retirePages() { return tryRetirePages (200); }
        bool tryRetirePages (int attempts);
        bool retiringVersion = false; // readerLock
        std::optional<VersionPositionView> inspectVersionPositionLocked (std::uint64_t generation,
                                                                       std::int64_t position) const noexcept;

        mutable std::array<Page, pageCount> pages;
        // Non-RT reader owners only: refill/open/close. Control service and cue
        // publication do not wait for decoding. render/request/readyAt take no lock.
        const ServiceMode serviceMode;
        const bool cancellableVersionRefill;
        std::atomic<bool> refillShutdown {false};
        std::atomic<std::uint64_t> refillRetiredOpen {0};
        std::atomic<std::uint8_t> sourceVerified { 1 }, readerIdentityValid { 1 }, sourceRejected { 0 };
        std::atomic<std::uint64_t> sourceUnavailableState { 0 };
        // Open identity has a short publication lock independent of decoder I/O.
        juce::CriticalSection identityLock;
        std::weak_ptr<const revision_detail::PinnedSource> publishedOwner;
        std::uint64_t publishedOpen = 0;
        std::atomic<std::uint64_t> replacementOpen {0};
        juce::CriticalSection readerLock;
        juce::CriticalSection cueLock;
        // Swapping this handle alone does not adopt a bank: bank flags and
        // page slot data stay at their original addresses until separately admitted.
        DecoderOwner decode; // readerLock only
        std::atomic<std::int64_t> failedPageStart { -1 };
        std::atomic<unsigned> requiredReadFailures { 0 };
        std::atomic<bool> quiet { false };
        std::atomic<bool> openState { false };
        std::atomic<std::uint64_t> suspendedNormal {0};
        std::atomic<std::int64_t> requestedPosition { 0 };
        std::atomic<std::uint64_t> activeGeneration { 0 };
        std::atomic<std::int64_t> sourceLength { 0 };
        std::atomic<int> sourceChannels { 0 };   // the track's channels (page layout)
        std::atomic<int> fileChannels { 0 };     // the file's channels (1 or the same as the track)
        std::atomic<int> pageFrames { 0 };
        std::int64_t pinnedCueStart = 0;
        std::int64_t pinnedCueEnd = 0;
        bool pinnedCueLoops = false;
    };
}
