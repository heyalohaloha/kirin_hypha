#pragma once

#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>

// Private to the JUCE/static Rust link. Public FFI and stored data stay unchanged.
struct KirinHypha;
extern "C" void kirin_hypha_set_host_component_activation_stamp (
    KirinHypha*, bool, std::uint64_t, std::uint64_t, bool);

namespace hypha::signal_state_contract
{
    // The existing Processor handleLock owns both this state and handle swaps;
    // no part of this object is read by processBlock.
    class HostComponentActivation
    {
    public:
        using Clock = std::chrono::steady_clock;
        struct Stamp { bool active; std::uint64_t generation, offAgeNanos; };

        void observe (bool next, Clock::time_point now = Clock::now()) noexcept
        {
            if (next == active) return;
            active = next;
            if (generation != std::numeric_limits<std::uint64_t>::max()) ++generation;
            if (! active) offSince = now;
        }

        Stamp stamp (Clock::time_point now = Clock::now()) const noexcept
        {
            const auto elapsed = active || now < offSince ? std::chrono::nanoseconds { 0 }
                : std::chrono::duration_cast<std::chrono::nanoseconds> (now - offSince);
            return { active, generation, static_cast<std::uint64_t> (elapsed.count()) };
        }

        void publish (KirinHypha* handle, bool restoring) const noexcept
        {
            const auto value = stamp();
            kirin_hypha_set_host_component_activation_stamp (handle, value.active, value.generation,
                                                             value.offAgeNanos, restoring);
        }

    private:
        Clock::time_point offSince {};
        std::uint64_t generation = 1;
        bool active = true;
    };

    // Watch must not treat a short musical rest as a transport stop. Keep the state active
    // while the exact LUFS-S window can still contain audible samples; after one full 3 s
    // Short-term window of silence, Inactive is again truthful.
    class WatchSilenceGate
    {
    public:
        static constexpr bool eligible (bool bypassed,
                                        bool recording,
                                        bool measurementTimelineActive) noexcept
        {
            return ! bypassed && ! recording && measurementTimelineActive;
        }

        // A wall-clock callback delay is not a transport fact: CPU overload and offline render
        // scheduling can pause processBlock while the musical sample timeline remains continuous.
        // Start a new Watch pass only when the host-provided sample range is discontinuous.
        static constexpr bool sampleTimelineStartsNewPass (bool hasPosition,
                                                           bool previousPositionValid,
                                                           int64_t positionSamples,
                                                           int64_t previousPositionSamples,
                                                           uint64_t previousNumFrames) noexcept
        {
            if (! hasPosition || ! previousPositionValid
                || previousNumFrames > static_cast<uint64_t> (std::numeric_limits<int64_t>::max()))
                return false;
            const auto frames = static_cast<int64_t> (previousNumFrames);
            if (previousPositionSamples > std::numeric_limits<int64_t>::max() - frames)
                return true;
            return positionSamples != previousPositionSamples + frames;
        }

        bool observeBlock (bool watchTimelineEligible,
                           bool sampleTimelineStartedNewPass,
                           bool silent,
                           uint64_t numFrames,
                           double sampleRate) noexcept
        {
            if (sampleTimelineStartedNewPass)
                reset();

            if (! watchTimelineEligible || ! std::isfinite (sampleRate) || sampleRate <= 0.0)
            {
                reset();
                return false;
            }

            if (! silent)
            {
                heardAudibleSignal = true;
                silentFrames = 0;
                return true;
            }

            if (! heardAudibleSignal)
                return false;

            const auto remaining = std::numeric_limits<uint64_t>::max() - silentFrames;
            silentFrames += numFrames > remaining ? remaining : numFrames;
            if (silentFrames >= silenceWindowFrames (sampleRate))
            {
                reset();
                return false;
            }
            return true;
        }

        void reset() noexcept
        {
            silentFrames = 0;
            heardAudibleSignal = false;
        }

        static constexpr double silenceWindowSeconds = 3.0; // LUFS-S の窓。RUN はここで行が分かれる

        static uint64_t silenceWindowFrames (double sampleRate) noexcept
        {
            const double frames = sampleRate * silenceWindowSeconds;
            if (frames >= static_cast<double> (std::numeric_limits<uint64_t>::max()))
                return std::numeric_limits<uint64_t>::max();
            return frames <= 1.0 ? 1 : static_cast<uint64_t> (frames);
        }

    private:
        uint64_t silentFrames = 0;
        bool heardAudibleSignal = false;
    };

    /// The shared heartbeat evaluator distinguishes a stopped processor from a scheduling gap.
    /// Start a pass only when that shared state returns from unavailable to Active.
    static constexpr bool availabilityStartsNewPass (uint8_t previousSignalState,
                                                      uint8_t currentSignalState,
                                                      bool recording) noexcept
    {
        constexpr uint8_t inactive = 0;
        constexpr uint8_t active = 1;
        constexpr uint8_t bypassed = 2;
        return ! recording
            && (previousSignalState == inactive || previousSignalState == bypassed)
            && currentSignalState == active;
    }
}
