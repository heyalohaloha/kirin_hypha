#include "../HyphaJsonText.h"
#include "ReferenceBlockLimit.h"
#include "ReferenceRuntimeACapture.h"
#include "ReferenceTestCommitObserver.h"
#include "../AtomicFile.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include <juce_cryptography/juce_cryptography.h>

#if JUCE_MAC || JUCE_LINUX
 #include <sys/stat.h>
#endif

namespace hypha::reference_audition
{
    namespace
    {
        constexpr float silenceThreshold = 1.0e-7f;
        constexpr std::int64_t captureSeconds = 4;
        constexpr std::int64_t receiptLeaseMs = 1'500;
        constexpr std::int64_t maximumReceiptAgeMs = 10'000;
        constexpr std::int64_t publishIntervalMs = 500;
        constexpr std::int64_t maximumSafeInteger = 9'007'199'254'740'991;

        bool safeRuntimeId (const juce::String& value)
        {
            if (value.isEmpty() || value.length() > 160)
                return false;
            for (auto character : value)
                if (! ((character >= 'a' && character <= 'z')
                       || (character >= 'A' && character <= 'Z')
                       || (character >= '0' && character <= '9')
                       || character == '.' || character == '_'
                       || character == ':' || character == '-'))
                    return false;
            return true;
        }

        bool replaceJsonAtomically (const juce::File& target, const juce::var& value)
        {
            const auto parent = target.getParentDirectory();
            if (target == juce::File() || ! parent.createDirectory()
                || parent.isSymbolicLink() || target.isSymbolicLink())
                return false;
            const auto contents = hypha::json_text::toString (value, true) + "\n";
            if (contents.getNumBytesAsUTF8() > 8'192)
                return false;
            juce::TemporaryFile temporary (target, hypha::storage::temporarySibling (target));
            {
                auto stream = temporary.getFile().createOutputStream();
                if (stream == nullptr || ! stream->openedOk()
                    || ! stream->writeText (contents, false, false, "\n"))
                    return false;
                stream->flush();
                if (stream->getStatus().failed())
                    return false;
            }
            if (! temporary.overwriteTargetFileWithTemporary())
                return false;
           #if JUCE_MAC || JUCE_LINUX
            if (::chmod (target.getFullPathName().toRawUTF8(), S_IRUSR | S_IWUSR) != 0)
            {
                target.deleteFile();
                return false;
            }
           #endif
            return true;
        }

        bool activeSample (float value)
        {
            return std::isfinite (value) && std::abs (value) >= silenceThreshold;
        }

        bool finiteSample (float value)
        {
            return std::isfinite (value);
        }
    }

    RuntimeACapture::RuntimeACapture (juce::File transportRootIn)
        : root (std::move (transportRootIn)),
          queueSamples (static_cast<size_t> (queueSlotCount * maximumBlockFrames * 2), 0.0f)
    {
    }

    RuntimeACapture::~RuntimeACapture()
    {
        disconnect();
    }

    juce::File RuntimeACapture::captureFile (const juce::String& runtimeInstanceId) const
    {
        return safeRuntimeId (runtimeInstanceId)
            ? root.getChildFile ("a_captures").getChildFile (runtimeInstanceId + ".json")
            : juce::File {};
    }

    void RuntimeACapture::markDiscontinuity() noexcept
    {
        continuityGeneration.fetch_add (1, std::memory_order_release);
    }

    void RuntimeACapture::observe (const juce::AudioBuffer<float>& input,
                                   std::int64_t startSample,
                                   bool positionValid,
                                   bool playing,
                                   bool aSelected, chain_trace::VersionTraceProbe* trace) noexcept
    {
        const auto frames = input.getNumSamples();
        const auto channels = input.getNumChannels();
        // With no PCM there is no sample interval to add or retire. The next
        // real block still has to join the last observed sample exactly.
        if (frames == 0 && positionValid && playing && aSelected && (channels == 1 || channels == 2)
            && captureEnabled.load (std::memory_order_acquire)) return;
        const bool active = captureEnabled.load (std::memory_order_acquire)
                         && positionValid && playing && aSelected && startSample >= 0
                         && frames > 0 && frames <= referenceBlockFrames
                         && (channels == 1 || channels == 2)
                         && startSample <= maximumSafeInteger - frames;
        if (! active)
        {
            if (trace) trace->observe (1);
            if (producerActive)
                markDiscontinuity();
            producerActive = false;
            return;
        }

        const auto currentWrite = writeSlot.load (std::memory_order_relaxed);
        // Reserve the entire host block before publishing any of its slots.
        const auto slots = static_cast<unsigned> ((frames + maximumBlockFrames - 1) / maximumBlockFrames);
        const auto freeSlots = (readSlot.load (std::memory_order_acquire) + queueSlotCount - currentWrite - 1u) % queueSlotCount;
        if (slots > freeSlots)
        {
            if (trace) trace->observe (3);
            markDiscontinuity();
            producerActive = false;
            return;
        }
        if (producerActive)
        {
            const auto previousSlot = (currentWrite + queueSlotCount - 1u) % queueSlotCount;
            const auto& previous = blocks[previousSlot];
            if (previous.frames > 0
                && previous.startSample + previous.frames != startSample)
                markDiscontinuity();
        }
        producerActive = true;
        const auto generation = continuityGeneration.load (std::memory_order_acquire);
        auto nextWrite = currentWrite;
        for (int offset = 0; offset < frames; offset += maximumBlockFrames)
        {
            const auto count = juce::jmin (maximumBlockFrames, frames - offset);
            blocks[nextWrite] = { startSample + offset, count, channels, generation };
            auto* destination = queueSamples.data() + static_cast<size_t> (nextWrite * maximumBlockFrames * 2);
            for (int frame = 0; frame < count; ++frame)
                for (int channel = 0; channel < channels; ++channel)
                    destination[static_cast<size_t> (frame * channels + channel)]
                        = input.getReadPointer (channel)[offset + frame];
            nextWrite = (nextWrite + 1u) % queueSlotCount;
        }
        writeSlot.store (nextWrite, std::memory_order_release);
        if (trace) trace->observe (2);
    }

    void RuntimeACapture::discardQueued() noexcept
    {
       #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        const auto previousRead = readSlot.load (std::memory_order_relaxed);
       #endif
        readSlot.store (writeSlot.load (std::memory_order_acquire),
                        std::memory_order_release);
       #if defined(KIRIN_REFERENCE_TEST_COMMIT_OBSERVER)
        if (previousRead != readSlot.load (std::memory_order_relaxed))
            KIRIN_REFERENCE_COMMIT_FOR_TEST();
       #endif
    }

    void RuntimeACapture::resetAccumulator (bool preservePublished)
    {
        collecting = false;
        complete = false;
        captureStartSample = 0;
        capturedFrames = 0;
        lastObservedEndSample = 0;
        if (!preservePublished)
        {
            receipt.reset();
            std::atomic_store_explicit (
                &publishedAudio, std::shared_ptr<const RuntimeACaptureAudio> {},
                std::memory_order_release);
        }
        nextPublishAtMs = 0;
    }

    void RuntimeACapture::removeReceiptFile()
    {
        const auto file = captureFile (activeRuntimeInstanceId);
        if (file.existsAsFile() && ! file.isSymbolicLink())
            file.deleteFile();
    }

    void RuntimeACapture::disconnect()
    {
        observationArmed.store (false, std::memory_order_release);
        captureEnabled.store (false, std::memory_order_release);
        removeReceiptFile();
        resetAccumulator();
        discardQueued();
        activeBindingId.clear();
        activeRuntimeInstanceId.clear();
        activeSampleRateHz = 0;
        activeChannels = 0;
        previousHash.clear();
        previousRevisionId.clear();
    }

    void RuntimeACapture::consumeBlock (const Block& block, const float* samples,
                                        std::int64_t targetFrames, std::int64_t nowMs)
    {
        juce::ignoreUnused (nowMs);
        if (block.continuityGeneration != consumedGeneration
            || block.channels != activeChannels)
            return;
        if (complete && localObservation) resetAccumulator (true);
        int offset = 0;
        if (! collecting && ! complete)
        {
            if(localObservation && gridEnabled && activeSampleRateHz>0)
            {
                const auto remainder=((block.startSample-gridAnchor)%activeSampleRateHz+activeSampleRateHz)%activeSampleRateHz;
                offset=int(remainder ? std::min<std::int64_t>(block.frames,activeSampleRateHz-remainder) : 0);
            }
            while (offset < block.frames && !(localObservation && gridEnabled))
            {
                bool content = false;
                for (int channel = 0; channel < activeChannels; ++channel)
                    content = content || activeSample (
                        samples[static_cast<size_t> (offset * activeChannels + channel)]);
                if (content)
                    break;
                ++offset;
            }
            if (offset == block.frames)
                return;
            collecting = true;
            captureStartSample = block.startSample + offset;
            lastObservedEndSample = captureStartSample;
        }

        if (complete)
        {
            if (block.startSample != lastObservedEndSample)
                resetAccumulator();
            else
                lastObservedEndSample = block.startSample + block.frames;
            return;
        }
        if (! collecting || block.startSample + offset != lastObservedEndSample)
        {
            resetAccumulator();
            return;
        }

        const auto available = static_cast<std::int64_t> (block.frames - offset);
        const auto framesToCopy = static_cast<int> (
            std::min (available, targetFrames - capturedFrames));
        capturedSamples.resize (static_cast<size_t> (targetFrames * activeChannels));
        for (int frame = 0; frame < framesToCopy; ++frame)
        {
            for (int channel = 0; channel < activeChannels; ++channel)
            {
                const auto value = samples[static_cast<size_t> (
                    (offset + frame) * activeChannels + channel)];
                if (! finiteSample (value))
                {
                    resetAccumulator();
                    return;
                }
                capturedSamples[static_cast<size_t> (
                    (capturedFrames + frame) * activeChannels + channel)] = value;
            }
        }
        capturedFrames += framesToCopy;
        lastObservedEndSample = block.startSample + offset + framesToCopy;
        if (capturedFrames == targetFrames)
        {
            finishCapture (nowMs);
            lastObservedEndSample = block.startSample + block.frames;
        }
    }

    void RuntimeACapture::finishCapture (std::int64_t nowMs)
    {
        const auto sampleCount = capturedFrames * activeChannels;
        if (sampleCount < 1 || sampleCount > maximumCaptureFrames * 2)
        {
            resetAccumulator();
            return;
        }
        juce::MemoryBlock canonical (static_cast<size_t> (sampleCount * 4), true);
        auto* output = static_cast<std::uint8_t*> (canonical.getData());
        for (std::int64_t index = 0; index < sampleCount; ++index)
        {
            const float normalized = capturedSamples[static_cast<size_t> (index)] == 0.0f
                ? 0.0f : capturedSamples[static_cast<size_t> (index)];
            std::uint32_t bits = 0;
            std::memcpy (&bits, &normalized, sizeof (bits));
            output[index * 4] = static_cast<std::uint8_t> (bits & 0xffu);
            output[index * 4 + 1] = static_cast<std::uint8_t> ((bits >> 8u) & 0xffu);
            output[index * 4 + 2] = static_cast<std::uint8_t> ((bits >> 16u) & 0xffu);
            output[index * 4 + 3] = static_cast<std::uint8_t> ((bits >> 24u) & 0xffu);
        }
        const auto hash = juce::SHA256 (canonical).toHexString();
        if (hash != previousHash || previousRevisionId.isEmpty())
        {
            previousHash = hash;
            previousRevisionId = juce::Uuid().toDashedString();
        }
        RuntimeACaptureReceipt next;
        next.bindingId = activeBindingId;
        next.runtimeInstanceId = activeRuntimeInstanceId;
        next.dawRevisionId = previousRevisionId;
        next.sampleRateHz = activeSampleRateHz;
        next.channels = activeChannels;
        next.startSample = captureStartSample;
        next.frameCount = capturedFrames;
        next.cuePcmSha256 = hash;
        next.capturedAtMs = nowMs;
        receipt = std::move (next);
        auto audio = std::make_shared<RuntimeACaptureAudio>();
        audio->dawRevisionId = receipt->dawRevisionId;
        audio->cuePcmSha256 = receipt->cuePcmSha256;
        audio->sampleRateHz = activeSampleRateHz;
        audio->channels = activeChannels;
        audio->startSample = captureStartSample;
        audio->frameCount = capturedFrames;
        audio->continuity = consumedGeneration;
        audio->interleaved.assign (
            capturedSamples.begin(),
            capturedSamples.begin() + static_cast<std::ptrdiff_t> (sampleCount));
        std::atomic_store_explicit (
            &publishedAudio, std::shared_ptr<const RuntimeACaptureAudio> (std::move (audio)),
            std::memory_order_release);
        collecting = false;
        complete = true;
        nextPublishAtMs = 0;
        KIRIN_REFERENCE_COMMIT_FOR_TEST();
    }

    void RuntimeACapture::publishReceipt (const RuntimeABinding& binding,
                                          std::int64_t nowMs)
    {
        if (! receipt || nowMs < nextPublishAtMs
            || nowMs > receipt->capturedAtMs + maximumReceiptAgeMs)
            return;
        const auto expiresAt = std::min ({
            binding.leaseExpiresAtMs,
            nowMs + receiptLeaseMs,
            receipt->capturedAtMs + maximumReceiptAgeMs,
        });
        if (expiresAt <= nowMs || expiresAt <= receipt->capturedAtMs)
            return;
        receipt->hostProcessId = binding.hostProcessId;
        receipt->workId = binding.workId;
        receipt->recordingId = binding.recordingId;
        receipt->leaseExpiresAtMs = expiresAt;

        auto object = new juce::DynamicObject();
        object->setProperty ("format", "kirin_hypha_reference_a_capture");
        object->setProperty ("version", "1.0");
        object->setProperty ("binding_id", receipt->bindingId);
        object->setProperty ("runtime_instance_id", receipt->runtimeInstanceId);
        object->setProperty ("host_process_id",
                             static_cast<juce::int64> (receipt->hostProcessId));
        object->setProperty ("work_id", receipt->workId);
        object->setProperty ("recording_id", receipt->recordingId);
        object->setProperty ("daw_revision_id", receipt->dawRevisionId);
        object->setProperty ("sample_rate_hz", receipt->sampleRateHz);
        object->setProperty ("channels", static_cast<juce::int64> (receipt->channels));
        object->setProperty ("start_sample", receipt->startSample);
        object->setProperty ("frame_count", receipt->frameCount);
        object->setProperty ("cue_pcm_sha256", receipt->cuePcmSha256);
        object->setProperty ("captured_at_ms", receipt->capturedAtMs);
        object->setProperty ("lease_expires_at_ms", receipt->leaseExpiresAtMs);
        const juce::var value (object);
        if (replaceJsonAtomically (captureFile (binding.runtimeInstanceId), value))
            nextPublishAtMs = nowMs + publishIntervalMs;
    }

    void RuntimeACapture::service (const std::optional<RuntimeABinding>& binding,
                                   std::int64_t sampleRateHz,
                                   int channels,
                                   std::int64_t nowMs,
                                   const juce::String& localRuntimeId)
    {
        const bool local = safeRuntimeId (localRuntimeId);
        const bool authorityValid = (local || (binding.has_value()
            && binding->issuedAtMs <= nowMs && binding->leaseExpiresAtMs >= nowMs))
            && sampleRateHz >= 8'000 && sampleRateHz <= 768'000
            && (channels == 1 || channels == 2)
            && nowMs >= 0 && nowMs <= maximumSafeInteger - receiptLeaseMs;
        KIRIN_REFERENCE_AUTHORITY_FOR_TEST (this, nowMs, binding ? binding->issuedAtMs : 0,
            binding ? binding->leaseExpiresAtMs : 0, binding.has_value(), authorityValid, local);
        if (! authorityValid)
        {
            observationArmed.store (false, std::memory_order_release);
            captureEnabled.store (false, std::memory_order_release);
            if (receipt || ! activeBindingId.isEmpty())
            {
                KIRIN_REFERENCE_CAPTURE_RESET_FOR_TEST (this, "authority_unavailable", nowMs);
                removeReceiptFile();
            }
            resetAccumulator();
            discardQueued();
            activeBindingId.clear();
            activeRuntimeInstanceId.clear();
            return;
        }
        const auto bindingId = local ? juce::String {} : binding->bindingId;
        const auto runtimeId = local ? localRuntimeId : binding->runtimeInstanceId;
        localObservation = local;
        if (activeBindingId != bindingId
            || activeRuntimeInstanceId != runtimeId
            || activeSampleRateHz != sampleRateHz || activeChannels != channels)
        {
            KIRIN_REFERENCE_CAPTURE_RESET_FOR_TEST (this, "binding_or_format_changed", nowMs);
            removeReceiptFile();
            resetAccumulator();
            discardQueued();
            previousHash.clear();
            previousRevisionId.clear();
            activeBindingId = bindingId;
            activeRuntimeInstanceId = runtimeId;
            activeSampleRateHz = sampleRateHz;
            activeChannels = channels;
            consumedGeneration = continuityGeneration.load (std::memory_order_acquire);
        }

        const auto generation = continuityGeneration.load (std::memory_order_acquire);
        if (generation != consumedGeneration)
        {
            KIRIN_REFERENCE_CAPTURE_RESET_FOR_TEST (this, "continuity_changed", nowMs);
            if (!local) removeReceiptFile();
            resetAccumulator();
            discardQueued();
            consumedGeneration = generation;
        }
        const auto targetFrames = std::min (
            maximumCaptureFrames, activeSampleRateHz * captureSeconds);
        captureEnabled.store (true, std::memory_order_release);
        observationArmed.store (local && gridEnabled, std::memory_order_release);
        const bool hadFileReceipt = !local && receipt.has_value();
        // Drain only this published batch. A continuing producer cannot occupy
        // the control worker indefinitely by adding audio while it is reading.
        const auto drainUntil = writeSlot.load (std::memory_order_acquire);
        for (;;)
        {
            const auto currentRead = readSlot.load (std::memory_order_relaxed);
            if (currentRead == drainUntil)
                break;
            const auto block = blocks[currentRead];
            const auto* samples = queueSamples.data()
                + static_cast<size_t> (currentRead * maximumBlockFrames * 2);
            consumeBlock (block, samples, targetFrames, nowMs);
            readSlot.store ((currentRead + 1u) % queueSlotCount,
                            std::memory_order_release);
            KIRIN_REFERENCE_COMMIT_FOR_TEST();
        }
        // A discontinuity can arrive while a completed block is being hashed.
        // Do not refresh the old file's lease or keep it after its PCM is retired.
        if (continuityGeneration.load (std::memory_order_acquire) != consumedGeneration)
        {
            if (!local) removeReceiptFile();
            resetAccumulator();
            return;
        }
        if (hadFileReceipt && !receipt) removeReceiptFile();
        if (receipt && nowMs > receipt->capturedAtMs + maximumReceiptAgeMs)
        {
            KIRIN_REFERENCE_CAPTURE_RESET_FOR_TEST (this, "capture_expired", nowMs);
            removeReceiptFile();
            resetAccumulator();
        }
        if (!local)
        {
            publishReceipt (*binding, nowMs);
            if (continuityGeneration.load (std::memory_order_acquire) != consumedGeneration)
                removeReceiptFile();
        }
    }
}
