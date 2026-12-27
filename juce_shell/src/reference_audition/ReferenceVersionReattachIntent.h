#pragma once

#include "ReferenceRuntimeV2Source.h"
#include <chrono>
#include <cstdint>
#include <optional>
#include <utility>

namespace hypha::reference_audition
{
    struct ReferenceMountObservation
    {
        juce::String path, fsId;
        bool valid() const noexcept { return path.isNotEmpty() && fsId.isNotEmpty(); }
        bool stillMountedAt (const juce::String& observedPath, const juce::String& observedId) const noexcept
        { return valid() && (path == observedPath || fsId == observedId); }
    };

    // Worker/control only. No reader, PCM page, or output permit is kept here.
    struct ReferenceVersionReattachIntent
    {
        using Clock = std::chrono::steady_clock;
        static constexpr auto maxWait = std::chrono::seconds { 120 };
        enum class MediaEvidence { none, physicallyUnavailable, remountedDevice };

        struct Identity
        {
            juce::String entry, work, recording, version, fileSha, pcmSha, device;
            RuntimeAudioFacts audio;

            bool complete() const noexcept
            {
                return entry.isNotEmpty() && work.isNotEmpty() && recording.isNotEmpty()
                    && version.isNotEmpty() && fileSha.length() == 64 && pcmSha.length() == 64
                    && device.isNotEmpty() && audio.sampleRateHz > 0 && audio.channels > 0
                    && audio.totalSampleFrames > 0;
            }

            static Identity capture (const juce::String& entryId, const RuntimeCandidate& candidate,
                                     const RuntimeSource& source)
            {
                if (candidate.sourceKind != "work_version" || source.sourceKind != "work_version")
                    return {};
                return { entryId, candidate.sourceWorkId, candidate.sourceRecordingId,
                         candidate.sourceVersionId, source.sourceFileSha256, source.sourcePcmSha256,
                         source.revision.deviceId, source.audio };
            }

            bool sameAudio (const Identity& rhs) const noexcept
            {
                return complete() && rhs.complete() && entry == rhs.entry && work == rhs.work
                    && recording == rhs.recording && version == rhs.version
                    && fileSha == rhs.fileSha && pcmSha == rhs.pcmSha
                    && audio.sampleRateHz == rhs.audio.sampleRateHz && audio.channels == rhs.audio.channels
                    && audio.totalSampleFrames == rhs.audio.totalSampleFrames;
            }
        };

        Identity source;
        std::uint64_t selectionGeneration = 0;
        std::int64_t omissionRevision = 0;
        Clock::time_point expiry;
        MediaEvidence evidence = MediaEvidence::none;
        ReferenceMountObservation previousMount;
        juce::String remountedDevice;

        static std::optional<ReferenceVersionReattachIntent> begin (
            Identity source, std::uint64_t generation, std::int64_t revision, Clock::time_point firstOmission)
        {
            if (! source.complete() || generation == 0 || revision <= 0)
                return std::nullopt;
            return ReferenceVersionReattachIntent {
                std::move (source), generation, revision, firstOmission + maxWait, MediaEvidence::none, {}, {}
            };
        }

        bool waiting (std::uint64_t activeGeneration, Clock::time_point now) const noexcept
        {
            return activeGeneration == selectionGeneration && now < expiry;
        }

        // This only authorizes a detached verification attempt. Even a match here
        // is not permission to resume audio: the current transport, reader/page,
        // output authority, and selection must all be rechecked at adoption.
        bool mayPrepare (const Identity& candidate, std::uint64_t activeGeneration,
                         std::int64_t acceptedRevision, Clock::time_point now) const noexcept
        {
            return waiting (activeGeneration, now) && acceptedRevision > omissionRevision
                && source.sameAudio (candidate)
                && (evidence == MediaEvidence::physicallyUnavailable
                    || (evidence == MediaEvidence::remountedDevice && remountedDevice.isNotEmpty()
                        && source.device != remountedDevice && candidate.device == remountedDevice));
        }
    };
}
