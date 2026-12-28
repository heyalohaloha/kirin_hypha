#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>
#include "HyphaVuNeedleMotion.h"
#include "HyphaVuRectifier.h"
#include "HyphaVu49SampleCheckpoints.h"

namespace hypha::hybrid_vu
{
// Needle-only full-wave rectification and moving-coil response. Meter Session, Capture,
// Record, footer and calibration keep their existing Rust measurements and bytes.
// prepare() computes the sample transition; push() only reads input and publishes atomics.
class LiveTap
{
public:
    static constexpr int maxChannels = 2;
    struct EndpointReading
    {
        std::array<NeedleState, maxChannels> needles {};
        std::uint64_t wallNanos = 0;
        double aheadSeconds = 0.0;
        int channels = 0;
        bool feeding = false, coherent = false;
    };

    void prepare (double sampleRate, int maxBlockFrames)
    {
        rate = sampleRate;
        rectifier.prepare(rate,maxBlockFrames);
        sampleStep = NeedleStep::forSeconds (std::isfinite (rate) && rate >= 8'000.0 ? 1.0 / rate : 0.0);
        tracking = false;
        owedNanos = lastNanos = 0;
        lastHasPosition = false;
        seenSpan = span.load (std::memory_order_acquire);
        reset();
    }

    // Every change starts a new input span, including off -> on between two callbacks.
    void setEnabled (bool next) noexcept
    {
        if (wanted.load (std::memory_order_acquire) != next) span.fetch_add (1, std::memory_order_acq_rel);
        wanted.store (next, std::memory_order_release);
    }
    bool enabled() const noexcept { return wanted.load (std::memory_order_acquire); }

    // Audio thread only. `interleaved` holds `frames` x `channels` samples as handed to the meter.
    // A test feeds steady, continuous blocks through this form.
    void push (const float* interleaved, int frames, int channels) noexcept
    { push (interleaved, frames, channels, lastPlaying, false, 0, 0); }

    // Discontinuities end the input span, never freeze the physical state or substitute a
    // stale 100 ms meter publication. A callback gap is zero input for its elapsed duration.
    void push (const float* interleaved, int frames, int channels, bool playing, bool hasPosition,
               std::int64_t position, std::uint64_t callbackNanos, bool remote = false) noexcept
    {
        pushWithSlices (interleaved, frames, channels, playing, hasPosition, position, callbackNanos,
                        remote, false, [] (const LiveCheckpoint&) noexcept {});
    }

    // Keep continuity/finite-input validation and ordinary plugin publication once per host
    // callback. A display-only observer can also see real intermediate oscillator states.
    template <class PublishSlice>
    void pushWithSlices (const float* interleaved, int frames, int channels, bool playing,
                        bool hasPosition, std::int64_t position, std::uint64_t callbackNanos,
                        bool remote, bool slices, PublishSlice&& emit,
                        Vu49SampleCheckpoints* peer = nullptr, bool wireIntactPlaybackOffsets = false) noexcept
    {
        const bool previousPeer = peerActive;
        peerActive = false;
        if (peer != nullptr) { peer->valid = false; peer->used = 0; }
        if (! remote && ! wanted.load (std::memory_order_acquire)) { interrupt(); return; }
        if (interleaved == nullptr || frames <= 0 || channels <= 0 || ! std::isfinite (rate) || rate < 8'000.0) return;
        const int tapped = std::min (channels, maxChannels);
        const auto currentSpan = span.load (std::memory_order_acquire);
        // An unknown or nonrepresentable endpoint cannot prove continuity for a host position.
        const bool positionValid = hasPosition && position <= std::numeric_limits<std::int64_t>::max() - frames;
        bool continuous = tracking && currentSpan == seenSpan && tapped == activeChannels && playing == lastPlaying;
        if (continuous && playing && positionValid && lastHasPosition && position != expectedPosition) continuous = false;
        if (hasPosition && ! positionValid) continuous = false;
        if (callbackNanos != 0 && lastNanos != 0)
        {
            // The wall time owed is the previous block plus whatever earlier blocks ran ahead of real
            // time, so variable-length or bursty callbacks continue and only a real gap advances the zero-input response.
            const std::uint64_t allowance = owedNanos + lastBlockNanos;
            const std::uint64_t elapsed = callbackNanos > lastNanos ? callbackNanos - lastNanos : 0;
            // Beyond that endpoint the UI already coasts, even without a stop or position
            // notification. Integrate the same gap here so resumption cannot undo its return.
            if (elapsed > allowance && coast (elapsed - allowance)) rectifier.reset(); // 1 sample 未満の時計の丸めは空きではない
            owedNanos = std::min (allowance - std::min (allowance, elapsed), windowNanos);
        }
        if (! continuous)
            owedNanos = 0;
        // 整流の filter の前の音は、音の流れそのものが切れた時だけ捨てる（時間の空きは上の coast）。
        // 位置の飛びや再生の始まりで捨てると、止まっていない音で針が一瞬沈む。
        if (! tracking || currentSpan != seenSpan || tapped != activeChannels)
            rectifier.reset();
        tracking = true;
        seenSpan = currentSpan;
        activeChannels = tapped;
        lastPlaying = playing;
        lastHasPosition = positionValid;
        expectedPosition = positionValid ? position + frames : 0;
        lastNanos = callbackNanos;
        lastBlockNanos = toNanos (frames);
        finiteInput = allFinite (interleaved, frames, channels, tapped);
        if(!finiteInput)rectifier.reset();
        const int targetStep = static_cast<int> (
            std::clamp (std::floor (rate / 60.0), 1.0, static_cast<double> (frames)));
        const auto stepFor = [frames, targetStep] (unsigned maximumInterior) noexcept {
            return std::max (1 + (frames - 1) / static_cast<int> (maximumInterior + 1), targetStep);
        };
        const int stepFrames = stepFor (LiveReading::maxIntermediate);
        const int wireStep = stepFor (LiveReading::maxWireIntermediate);
        // The local needle can use the samples' offset within this intact callback even when
        // the host did not report a project position. That is not a Watch/presentation clock.
        const bool sliceCandidate = slices && playing && callbackNanos != 0 && frames > stepFrames && finiteInput;
        const bool positionedSlices = sliceCandidate && positionValid;
        const bool offsetSlices = sliceCandidate && ! hasPosition;
        // Ordinary intact playback may send offsets on the existing callback clock.
        // Do not call them project samples or publish them as positioned v49 evidence.
        const bool wireSlices = remote && (positionedSlices
            || (wireIntactPlaybackOffsets && offsetSlices && wireStep == stepFrames));
        const bool sliced = positionedSlices
            || (offsetSlices && (wireSlices || wanted.load (std::memory_order_acquire)));
        checkpointCount = 0;
        if (sliced) checkpoints[checkpointCount++] = { states, static_cast<double> (owedNanos) * 1.0e-9 };
        auto emitAt = [&] (int through, bool localPoint, bool wirePoint) noexcept {
            const LiveCheckpoint point { states, static_cast<double> (owedNanos + toNanos (through)) * 1.0e-9 };
            if (localPoint && checkpointCount < checkpoints.size())
                checkpoints[checkpointCount++] = point;
            if (!wirePoint) return;
            // The shipping consumer needs one point, not the full 49-slot reading.
            // Keep the legacy typed test observers source-compatible.
            if constexpr (std::is_invocable_v<PublishSlice&, const LiveCheckpoint&>)
                emit (point);
            else
            {
                LiveReading reading;
                reading.needles = point.needles;
                reading.aheadSeconds = point.aheadSeconds;
                reading.channels = tapped;
                reading.feeding = finiteInput;
                reading.coherent = true;
                reading.wallNanos = callbackNanos;
                emit (reading);
            }
        };
        int peerNext = -1;
        if (peer != nullptr && remote && positionedSlices && channels == tapped)
        {
            if (! previousPeer || ! continuous) ++peerGeneration;
            peer->begin (static_cast<int> (rate), frames, tapped, position, callbackNanos, peerGeneration);
            if (static_cast<double> (peer->rate) != rate) peer->valid = false;
            if (peer->valid) peer->capture (0, states);
            peerNext = peer->nextFrame();
        }
        int nextSlice = stepFrames, nextWire = wireStep;
        int chunkStart = 0, chunkEnd = 0;
        const bool rectify = finiteInput && ! rectifier.bypass();
        // Integrate whole runs between observers (rectifier chunk, peer point, slice point).
        for (int frame = 0; frame < frames;)
        {
            if (rectify && frame == chunkEnd)
            {
                chunkStart = frame; chunkEnd = frame + std::min (frames - frame, rectifier.maxFrames());
                rectifier.feed (interleaved + size_t (frame) * size_t (channels), chunkEnd - frame, channels, tapped);
            }
            int stop = rectify ? std::min (frames, chunkEnd) : frames;
            if (peerNext > frame) stop = std::min (stop, peerNext);
            if (sliced && nextSlice > frame) stop = std::min (stop, nextSlice);
            if (sliced && wireSlices && nextWire > frame) stop = std::min (stop, nextWire);
            // An invalid block is zero input for its FULL duration on both needles.
            // Never publish the unchanged last state as a new observation each callback.
            Magnitudes source {};
            for (int channel = 0; finiteInput && channel < tapped; ++channel)
                source[(size_t) channel] = rectify ? rectifier.chunk (channel) + (frame - chunkStart)
                    : interleaved + size_t (frame) * size_t (channels) + size_t (channel);
            const size_t stride = rectify ? 1 : size_t (channels);
            if (tapped == 2) integrate<2> (source, stride, stop - frame);
            else integrate<1> (source, stride, stop - frame);
            frame = stop;
            if (frame == peerNext)
            {
                peer->capture (peerNext, states);
                peerNext = peer->nextFrame();
            }
            if (sliced && frame < frames)
            {
                const bool localPoint = frame == nextSlice;
                const bool wirePoint = wireSlices && frame == nextWire;
                if (localPoint || wirePoint) emitAt (frame, localPoint, wirePoint);
                if (localPoint) nextSlice += std::min (stepFrames, frames - nextSlice);
                if (wirePoint) nextWire += std::min (wireStep, frames - nextWire);
            }
        }
        // 有限でも桁あふれする入力の後に、針を NaN のまま残さない（次の block から 0 で始め直す）。
        for (auto& state : states)
            if (! std::isfinite (state.value) || ! std::isfinite (state.velocity)) { state = {}; rectifier.reset(); }
        for (int channel = tapped; channel < maxChannels; ++channel) states[(size_t) channel] = {};
        if (peer != nullptr)
        {
            peer->finish (states);
            peerActive = peer->valid;
        }
        stateNanos = callbackNanos;
        stateAheadNanos = owedNanos + lastBlockNanos;
        publish();
        // The legacy final state is read once separately; do not duplicate it.
    }

    // Publish the preserved position AND velocity once. The UI continues the same zero-input
    // response even in hosts which stop calling processBlock altogether.
    void interrupt() noexcept
    {
        const bool wasTracking = tracking;
        tracking = false;
        // Keep the processed audio horizon: resumption and the UI coast from the same endpoint.
        checkpointCount = 0;
        if (wasTracking) publish();
    }

    // One terminal from the same bounded publication. The wire already
    // holds its interior points; it need not copy the local checkpoint array.
    EndpointReading readEndpoint() const noexcept
    {
        EndpointReading result;
        const auto before = generation.load();
        if ((before & 1u) != 0) return result;
        loadEndpointFields (result);
        if (publishedCheckpointCount.load() > publishedCheckpoints.size()) return {};
        result.coherent = before == generation.load();
        return result;
    }

    LiveReading reading() const noexcept
    {
        LiveReading result;
        const auto before = generation.load();
        if ((before & 1u) != 0) return result; // bounded read, never spin on the audio writer
        loadEndpointFields (result);
        result.checkpointCount = publishedCheckpointCount.load();
        if (result.checkpointCount > result.checkpoints.size()) return {};
        for (unsigned i = 0; i < result.checkpointCount; ++i)
        {
            const auto& point = publishedCheckpoints[i];
            result.checkpoints[i] = { {{
                { fromBits (point[1].load()), fromBits (point[2].load()) },
                { fromBits (point[3].load()), fromBits (point[4].load()) } }},
                fromBits (point[0].load()) };
        }
        result.generation = before;
        result.coherent = before == generation.load();
        return result;
    }
    std::array<double, maxChannels> read() const noexcept
    {
        const auto snapshot = reading();
        std::array<double, maxChannels> result {};
        for (int channel = 0; channel < maxChannels; ++channel)
            result[(size_t) channel] = snapshot.coherent && snapshot.feeding && channel < snapshot.channels
                ? needleDbfs (snapshot.needles[(size_t) channel].value) : -INFINITY;
        return result;
    }

    double level (int channel) const noexcept
    {
        return channel >= 0 && channel < maxChannels ? read()[(size_t) channel] : -INFINITY;
    }

    // Advances once per published block (a test can confirm the publication interval).
    std::uint64_t publications() const noexcept { return generation.load (std::memory_order_acquire) / 2; }

private:
    static std::uint64_t toBits (double value) noexcept
    {
        std::uint64_t bits = 0;
        std::memcpy (&bits, &value, sizeof (bits));
        return bits;
    }
    static double fromBits (std::uint64_t bits) noexcept
    {
        double value = 0.0;
        std::memcpy (&value, &bits, sizeof (value));
        return value;
    }
    using Magnitudes = std::array<const float*, maxChannels>;

    // No early exit, so the compiler can test many samples at once.
    static bool allFinite (const float* interleaved, int frames, int channels, int tapped) noexcept
    {
        unsigned finite = 1u;
        if (channels == tapped)
            for (size_t i = 0, n = size_t (frames) * size_t (channels); i < n; ++i)
                finite &= static_cast<unsigned> (std::isfinite (interleaved[i]));
        else
            for (int frame = 0; frame < frames; ++frame)
                for (int channel = 0; channel < tapped; ++channel)
                    finite &= static_cast<unsigned> (std::isfinite (interleaved[(size_t) frame * (size_t) channels + (size_t) channel]));
        return finite != 0u;
    }
    // Local copies keep the state and the transition in registers; the arithmetic is unchanged.
    // Rectified values are never negative, so std::abs only matters for the unrectified path.
    template <int Count>
    void integrate (const Magnitudes& source, size_t stride, int count) noexcept
    {
        const auto step = sampleStep;
        auto local = states;
        for (int i = 0; i < count; ++i)
            for (int channel = 0; channel < Count; ++channel)
            {
                const float* values = source[(size_t) channel];
                const float magnitude = values != nullptr ? std::abs (values[size_t (i) * stride]) : 0.0f;
                const double input = magnitude < 1.0e-30f ? 0.0 : static_cast<double> (magnitude) * 1.5707963267948966;
                step.apply (local[(size_t) channel], input);
            }
        states = local;
    }
    std::uint64_t toNanos (int frames) const noexcept
    {
        return rate > 0.0 ? static_cast<std::uint64_t> (static_cast<double> (frames) * 1.0e9 / rate) : 0;
    }
    // True when at least one whole sample of zero input was integrated.
    bool coast (std::uint64_t nanos) noexcept
    {
        // Powers of the prepare-time transition: no transcendentals or new coefficients in RT.
        if (nanos > 10'000'000'000ull) { for (auto& state : states) state = {}; return true; }
        auto frames = static_cast<std::uint64_t> (static_cast<double> (nanos) * rate * 1.0e-9);
        auto step = sampleStep;
        const bool integrated = frames != 0;
        while (frames != 0)
        {
            if ((frames & 1u) != 0) for (auto& state : states) step.apply (state, 0.0);
            step = { step.a * step.a + step.b * step.c, step.b * (step.a + step.d),
                     step.c * (step.a + step.d), step.c * step.b + step.d * step.d };
            frames >>= 1u;
        }
        return integrated;
    }
    void reset() noexcept
    {
        for (auto& state : states) state = {};
        activeChannels = 0;
        lastBlockNanos = 0;
        stateNanos = stateAheadNanos = 0;
        checkpointCount = 0;
        publish();
    }
    void publish() noexcept
    {
        generation.fetch_add (1);
        for (int channel = 0; channel < maxChannels; ++channel)
        {
            published[(size_t) channel].store (toBits (states[(size_t) channel].value));
            velocities[(size_t) channel].store (toBits (states[(size_t) channel].velocity));
        }
        publishedChannels.store (activeChannels);
        publishedFeeding.store (tracking && finiteInput);
        publishedDuration.store (toBits (static_cast<double> (stateAheadNanos) * 1.0e-9));
        publishedNanos.store (stateNanos);
        for (unsigned i = 0; i < checkpointCount; ++i)
        {
            auto& point = publishedCheckpoints[i];
            const auto& checkpoint = checkpoints[i];
            point[0].store (toBits (checkpoint.aheadSeconds));
            point[1].store (toBits (checkpoint.needles[0].value));
            point[2].store (toBits (checkpoint.needles[0].velocity));
            point[3].store (toBits (checkpoint.needles[1].value));
            point[4].store (toBits (checkpoint.needles[1].velocity));
        }
        publishedCheckpointCount.store (checkpointCount);
        generation.fetch_add (1);
    }

    template<class Snapshot>
    void loadEndpointFields (Snapshot& result) const noexcept
    {
        for (int channel = 0; channel < maxChannels; ++channel)
            result.needles[(size_t) channel] = {
                fromBits (published[(size_t) channel].load()),
                fromBits (velocities[(size_t) channel].load()) };
        result.channels = publishedChannels.load();
        result.feeding = publishedFeeding.load();
        result.aheadSeconds = fromBits (publishedDuration.load());
        result.wallNanos = publishedNanos.load();
    }

    std::array<NeedleState, maxChannels> states {};
    std::array<LiveCheckpoint, LiveReading::maxIntermediate + 1> checkpoints {};
    unsigned checkpointCount = 0;
    std::array<std::array<std::atomic<std::uint64_t>, 5>, LiveReading::maxIntermediate + 1> publishedCheckpoints {};
    std::atomic<unsigned> publishedCheckpointCount { 0 };
    NeedleStep sampleStep;
    RectifierBlock rectifier;
    int activeChannels = 0;
    double rate = 0.0;
    bool tracking = false, finiteInput = true, lastPlaying = false, lastHasPosition = false;
    std::int64_t expectedPosition = 0;
    std::uint64_t lastNanos = 0, lastBlockNanos = 0, owedNanos = 0, seenSpan = 0;
    std::uint64_t stateNanos = 0, stateAheadNanos = 0;
    std::uint64_t peerGeneration = 0;
    bool peerActive = false;
    static constexpr std::uint64_t windowNanos = 300'000'000ull; // cap on wall time owed
    std::atomic<bool> wanted { false };
    std::atomic<std::uint64_t> span { 0 };          // bumped by every enable change (message thread)
    std::array<std::atomic<std::uint64_t>, maxChannels> published {}, velocities {};
    std::atomic<int> publishedChannels { 0 };
    std::atomic<bool> publishedFeeding { false };
    std::atomic<std::uint64_t> publishedDuration { 0 }, publishedNanos { 0 };
    std::atomic<std::uint64_t> generation { 0 };
};
static_assert (std::atomic<std::uint64_t>::is_always_lock_free && std::atomic<unsigned>::is_always_lock_free,
               "VU live publication must be lock-free");
}
