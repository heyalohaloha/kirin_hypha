#include "ReferenceRuntimeV2Blind.h"
#include "../AudibleRate.h"
#include "ReferenceAudioPages.h"
#include "ReferenceLiveInputRestore.h"
#include <cmath>
#include <cstring>
#include <limits>

namespace hypha::reference_audition
{
    bool RuntimeV2Blind::renderPausedA (juce::AudioBuffer<float>& buffer) noexcept
    {
        callbacksInFlight.fetch_add (1, std::memory_order_acq_rel);
        const auto state = lifecycle.load (std::memory_order_acquire);
        const bool paused = (state == armed || state == active || state == revealed) && wholeSong;
        if (paused)
        {
            rtSourceBlend = 0.0f;
            activeStimulus.store (0, std::memory_order_release);
            if (attenuationHoldActive.load (std::memory_order_acquire))
                hypha::applyFiniteAudibleGain (buffer, heldALinearGain.load (std::memory_order_acquire));
        }
        callbacksInFlight.fetch_sub (1, std::memory_order_release);
        return paused;
    }

    void RuntimeV2Blind::serviceStoppedReturn (bool playing, const std::atomic<std::uint64_t>& heartbeat,
                                              ReturnClock::time_point now) noexcept
    {
        if (lifecycle.load (std::memory_order_acquire) != returnRequested) return;
        // Only an explicit END may release the gate. A host can suspend callbacks
        // after its last playing report. This never credits either stimulus.
        snapshotReadersInFlight.fetch_add (1, std::memory_order_acq_rel);
        int expected = returnRequested;
        if (lifecycle.load (std::memory_order_acquire) == returnRequested && wholeSong)
        {
            const auto session = sessionSequence.load();
            const auto current = heartbeat.load (std::memory_order_acquire);
            if (waitingSession != session || waitingHeartbeat != current)
            {
                waitingSession = session;
                waitingHeartbeat = current;
                lastReturnProgress = now;
            }
            if (session && (! playing || now - lastReturnProgress >= std::chrono::seconds (2))
                && callbacksInFlight.load (std::memory_order_acquire) == 0
                && heartbeat.load (std::memory_order_acquire) == current)
                lifecycle.compare_exchange_strong (expected, normalConfirmed, std::memory_order_acq_rel);
        }
        snapshotReadersInFlight.fetch_sub (1, std::memory_order_release);
    }

    // Called only after the lifecycle has pinned all preparation-owned fields.
    bool RuntimeV2Blind::renderWholeSong (juce::AudioBuffer<float>& buffer,
                                         AudioPages& pages, std::int64_t position) noexcept
    {
        const auto release = [this] { callbacksInFlight.fetch_sub (1, std::memory_order_release); };
        const int count = buffer.getNumSamples();
        const auto length = pages.lengthInSamples();
        if (count < 1 || count > liveScratch.getNumSamples() || length <= 0
            || position == std::numeric_limits<std::int64_t>::min())
        { release(); return false; }
        const auto fadeFrames = juce::jmax (1, sampleRateHz / 200);
        const auto seed = pendingNormalBlend.exchange (-1.0f, std::memory_order_acq_rel);
        if (seed >= 0.0f)
        {
            rtSourceBlend = seed;
            rtSourceGainFrom = pendingNormalGain.load (std::memory_order_relaxed);
            rtSourceGainFrames = fadeFrames;
        }
        const int first = position < 0
            ? (position <= -static_cast<std::int64_t> (count) ? count : static_cast<int> (-position)) : 0;
        const auto sourceFirst = position < 0 ? 0 : position;
        const int available = sourceFirst < length
            ? static_cast<int> (juce::jmin<std::int64_t> (count - first, length - sourceFirst)) : 0;
        const auto request = stimulusRequest.load (std::memory_order_acquire);
        const int stimulus = static_cast<int> (request & 3);
        const int side = sideForStimulus (stimulus);
        const auto aGain = static_cast<float> (std::pow (10.0, aGainDb / 20.0));
        const auto bGain = static_cast<float> (std::pow (10.0, bGainDb / 20.0));
        // During the handoff emit raw V once and ramp its last real gain at
        // sample granularity. On ordinary blocks retain the original gain path.
        const bool bridged = rtSourceGainFrames > 0;
        for (int channel = 0; channel < channels; ++channel)
            std::memcpy (liveScratch.getWritePointer (channel), buffer.getReadPointer (channel),
                         static_cast<size_t> (count) * sizeof (float));
        if (available > 0)
        {
            // JUCE keeps the two channel pointers in its inline array. This view
            // neither allocates sample memory nor resizes the prepared scratch.
            juce::AudioBuffer<float> region (buffer.getArrayOfWritePointers(), channels, first, available);
            const auto pageResult = pages.needsReplacement() ? AudioPages::RenderResult::waitingForPages
                                                            : pages.renderResult (region, sourceFirst, bridged ? 1.0f : bGain);
            if (pageResult != AudioPages::RenderResult::rendered)
            {
                // A cache miss is a recoverable preparation wait, not evidence that the
                // immutable source or trial became invalid. AudioPages acquires every required
                // page before copying, but restore the captured live input explicitly so this
                // safety contract cannot be weakened by a later renderer change.
                restoreReferenceLiveInput (buffer, [&] (int channel) { return liveScratch.getReadPointer (channel); });
                if (pageResult == AudioPages::RenderResult::invalid) { release(); return false; }
                rtSourceBlend = 0.0f;
                activeStimulus.store (0, std::memory_order_release);
                if (aGainDb < 0.0)
                {
                    heldALinearGain.store (aGain, std::memory_order_relaxed);
                    attenuationHoldActive.store (true, std::memory_order_release);
                    hypha::applyFiniteAudibleGain (buffer, aGain);
                }
                release();
                return true;
            }
        }
        if (available == 0)
        {
            rtSourceBlend = 0.0f;
            activeStimulus.store (0, std::memory_order_release);
            if (attenuationHoldActive.load (std::memory_order_acquire)) hypha::applyFiniteAudibleGain (buffer, aGain);
            release(); return true;
        }
        const auto step = 1.0f / static_cast<float> (fadeFrames);
        std::uint64_t confirmedFrames = 0;
        for (int frame = 0; frame < count; ++frame)
        {
            const bool inRange = frame >= first && frame < first + available;
            const auto target = inRange && side == 1 ? 1.0f : 0.0f;
            if (target > rtSourceBlend) rtSourceBlend = juce::jmin (target, rtSourceBlend + step);
            else if (target < rtSourceBlend) rtSourceBlend = juce::jmax (target, rtSourceBlend - step);
            float rangeGain = 0.0f;
            if (inRange)
            {
                const auto sourceFrame = sourceFirst + (frame - first);
                rangeGain = juce::jlimit (0.0f, 1.0f,
                    static_cast<float> (juce::jmin (sourceFrame + 1, length - sourceFrame)) / fadeFrames);
            }
            const auto blend = rtSourceBlend * rangeGain;
            const bool transitioning = inRange && rtSourceGainFrames > 0;
            const auto sourceGain = transitioning
                ? rtSourceGainFrom + (bGain - rtSourceGainFrom) * (1.0f - rtSourceGainFrames * step) : bGain;
            if (transitioning) --rtSourceGainFrames;
            for (int channel = 0; channel < channels; ++channel)
            {
                const auto liveA = liveScratch.getSample (channel, frame) * aGain;
                const auto b = buffer.getSample (channel, frame) * (bridged ? sourceGain : 1.0f);
                const auto output = blend > 0.0f ? liveA + (b - liveA) * blend : liveA;
                buffer.setSample (channel, frame, hypha::finiteAudibleSample (output));
            }
            if (inRange && ((side == 0 && blend == 0.0f) || (side == 1 && blend == 1.0f && !transitioning))) ++confirmedFrames;
        }
        if (aGainDb < 0.0)
        {
            heldALinearGain.store (aGain, std::memory_order_relaxed);
            attenuationHoldActive.store (true, std::memory_order_release);
        }
        normalReturnRequired.store (true, std::memory_order_release);
        if (confirmedFrames != 0)
        {
            const auto sequence = callbackSequence.fetch_add (1, std::memory_order_acq_rel) + 1;
            auto firstSequence = firstCallbackSequence.load (std::memory_order_relaxed);
            if (firstSequence == 0) firstCallbackSequence.compare_exchange_strong (firstSequence, sequence, std::memory_order_relaxed);
            lastCallbackSequence.store (sequence, std::memory_order_release);
            (stimulus == 1 ? stimulusOneFrames : stimulusTwoFrames).fetch_add (confirmedFrames, std::memory_order_relaxed);
            const auto requested = request >> 2;
            if (confirmedSequence.exchange (requested, std::memory_order_acq_rel) != requested)
                (stimulus == 1 ? stimulusOneSwitches : stimulusTwoSwitches).fetch_add (1, std::memory_order_relaxed);
            activeStimulus.store (stimulus, std::memory_order_release);
            int expected = armed;
            lifecycle.compare_exchange_strong (expected, active, std::memory_order_acq_rel);
        }
        release(); return true;
    }
}
