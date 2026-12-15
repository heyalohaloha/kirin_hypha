#pragma once

#include "HyphaAppCompareWire.h"
#include <array>
#include <atomic>
#include <cstring>

namespace kirin::app_compare {
enum class Invalid : std::uint32_t {
    none = 0, full = 1, sequence = 2, stale = 3, gap = 4, deadline = 5,
    disconnected = 6, protectedAudio = 7
};

// A bounded handover for one already authenticated local producer and one RT
// consumer. No OS functions, allocation, waiting or locks in either hot path.
// Configuration and clearing PCM happen ONLY after both endpoints are quiescent.
template <std::size_t Slots = 4>
class Receiver final {
    static_assert(Slots > 1 && Slots <= 64 && (Slots & (Slots - 1)) == 0);
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);

public:
    struct Format {
        wire::Identity id{};
        std::uint32_t rateHz{}, clockDomain{};
        wire::Layout layout{};
        std::uint64_t maximumAgeNs{};
        // Only the live Windows product source may span a missing host callback.
        bool discardWindowsBacklog{};
    };
    struct OutputBlock {
        std::array<float, wire::maxFrames * 2u> samples{};
        std::uint64_t captureNs{};
        std::uint32_t frames{}, channels{}, lease{};
    };

    // Endpoints must be quiescent before destroying the receiver, like arm.
    ~Receiver() noexcept { clearQuiescent(); }

    // Host/transport guarantees quiescence and a fresh identity on every arm.
    // arm does not open any capture or change any output.
    bool armQuiescent(const Format& f) noexcept {
        clearQuiescent();
        if ((f.id.sessionLow | f.id.sessionHigh) == 0 || f.id.generation == 0 || f.id.formatGeneration == 0
            || (f.rateHz != 44100 && f.rateHz != 48000 && f.rateHz != 96000)
            || (f.layout != wire::Layout::mono && f.layout != wire::Layout::stereoLR)
            || f.clockDomain == 0 || f.maximumAgeNs == 0 || epoch_ == maxEpoch) return false;
        if (f.id.sessionLow == prior_.sessionLow && f.id.sessionHigh == prior_.sessionHigh
            && (f.id.generation <= prior_.generation || f.id.formatGeneration < prior_.formatGeneration)) return false;
        config_ = f; prior_ = f.id;
        sequence_ = 0; nextFrame_ = 0;
        write_.store(0, std::memory_order_relaxed);
        read_.store(0, std::memory_order_relaxed);
        const auto lease = ++epoch_ << reasonBits;
        windowsLease_.store(lease, std::memory_order_relaxed);
        state_.store(lease, std::memory_order_release);
        return true;
    }

    void clearQuiescent() noexcept {
        invalidate(Invalid::disconnected);
        // Clear transient PCM even when object lifetime ends. This is not
        // on the sound thread and cannot race either endpoint.
        for (auto& s : slots_) {
            volatile float* pcm = s.samples.data();
            for (std::size_t i = 0; i < s.samples.size(); ++i) pcm[i] = 0.0f;
            s.captureNs = 0; s.frames = 0; s.channels = 0;
        }
    }

    // May be called by another thread while RT is active. First cause wins.
    void invalidate(Invalid reason) noexcept {
        if (reason == Invalid::none) return;
        auto current = state_.load(std::memory_order_acquire);
        // There is at most one attempt in a given arm: other invalidators
        // either lose to the first reason or acquire the existing reason.
        if (enabled(current)) (void) state_.compare_exchange_strong(
            current, current | static_cast<std::uint32_t>(reason),
            std::memory_order_acq_rel, std::memory_order_acquire);
    }

    Invalid invalidReason() const noexcept {
        return static_cast<Invalid>(state_.load(std::memory_order_acquire) & reasonMask);
    }

    // Control and data originate on the same authenticated producer path.
    // Like submit(), this is not called during a quiescent arm or clear.
    bool handleControl(const wire::Control& c) noexcept {
        const auto state = state_.load(std::memory_order_acquire);
        if (!enabled(state)) return false;
        if (!same(c.identity, config_.id)) return reject(Invalid::stale);
        if (c.event == wire::ControlEvent::invalidate) {
            return reject(c.cause == wire::Cause::protectedAudio ? Invalid::protectedAudio : Invalid::disconnected);
        }
        if (c.event != wire::ControlEvent::state) return false;
        switch (c.state) {
            case wire::State::protectedAudio: return reject(Invalid::protectedAudio);
            case wire::State::permissionDeniedOrRevoked:
            case wire::State::interrupted:
            case wire::State::stopped:
            case wire::State::unsupported:
            case wire::State::unknownRoute: return reject(Invalid::disconnected);
            case wire::State::idle:
            case wire::State::needsPermission:
            case wire::State::noPlayback:
            case wire::State::audioValid: break;
        }
        return state_.load(std::memory_order_acquire) == state;
    }

    // Producer; callers supply current monotonic time in the authenticated clock
    // domain, not a value read by the host audio callback.
    bool submit(const std::uint8_t* bytes, std::size_t size, std::uint64_t nowNs) noexcept {
        const auto state = state_.load(std::memory_order_acquire);
        if (!enabled(state)) return false;
        wire::Audio block;
        if (wire::decodeAudio(bytes, size, block) != wire::Error::none || !same(block.identity, config_.id)
            || block.rateHz != config_.rateHz || block.layout != config_.layout
            || block.clockDomain != config_.clockDomain || !block.captureTimeValid) return reject(Invalid::stale);
        if (block.hasGap) return reject(Invalid::gap);
        if (sequence_ == std::numeric_limits<std::uint64_t>::max() || block.sequence != sequence_ + 1
            || (sequence_ != 0 && block.firstFrame != nextFrame_)) return reject(Invalid::sequence);
        if (!fresh(block.captureNs, nowNs)) return reject(Invalid::deadline);
        const auto w = write_.load(std::memory_order_relaxed);
        const bool pending = config_.discardWindowsBacklog
            && (windowsLease_.load(std::memory_order_acquire) & drainBit) != 0;
        const auto r = read_.load(std::memory_order_acquire);
        const bool full = w - r >= Slots;
        if (full && !config_.discardWindowsBacklog) return reject(Invalid::full);
        // Only the producer writes slots. The consumer may advance r after our
        // snapshot; an extra drain is safe, overwriting an unread slot is not.
        const bool discard = full || pending || (config_.discardWindowsBacklog && w != r
            && nowNs >= slots_[r % Slots].captureNs && nowNs - slots_[r % Slots].captureNs > config_.maximumAgeNs);
        const auto channels = block.layout == wire::Layout::mono ? 1u : 2u;
        auto* slot = discard ? nullptr : &slots_[w % Slots];
        if (slot) {
            slot->frames = block.frames;
            slot->channels = channels;
            slot->captureNs = block.captureNs;
        }
        const auto sampleCount = block.frames * channels;
        for (std::size_t i = 0; i < sampleCount; ++i) {
            const auto bits = wire::load32(block.pcm + i * 4u);
            if ((bits & 0x7f800000u) == 0x7f800000u) return reject(Invalid::stale);
            if (slot) std::memcpy(&slot->samples[i], &bits, sizeof(bits));
        }
        if (state_.load(std::memory_order_acquire) != state) return false;
        sequence_ = block.sequence; nextFrame_ = block.firstFrame + block.frames;
        if (slot) {
            write_.store(w + 1u, std::memory_order_release);
        } else if (!pending) {
            // No missing source sequence is excused: even discarded input has
            // passed every wire, timestamp, continuity and finite-sample test.
            // Revoke all cached tails without changing the arm or its gain.
            if (epoch_ == maxEpoch) return reject(Invalid::full);
            windowsLease_.store((++epoch_ << reasonBits) | drainBit, std::memory_order_release);
        }
        return state_.load(std::memory_order_acquire) == state;
    }

    // A false return means caller keeps A. The private scratch must not be
    // exposed to any output unless authorizeOutput succeeds immediately before
    // routing to the monitor-only E path on that callback.
    bool acquire(OutputBlock& scratch, std::uint64_t nowNs) noexcept {
        scratch.frames = 0; scratch.lease = 0;
        const auto state = state_.load(std::memory_order_acquire); // before reading
        if (!enabled(state)) return false;
        const auto lease = config_.discardWindowsBacklog ? windowsLease_.load(std::memory_order_acquire) : state;
        if ((lease & drainBit) != 0) {
            // Sole consumer owns read_. No producer publication until this ACK.
            // Leave A untouched this turn. Only newly published PCM may follow.
            read_.store(write_.load(std::memory_order_acquire), std::memory_order_release);
            windowsLease_.store(lease & ~drainBit, std::memory_order_release);
            return false;
        }
        const auto r = read_.load(std::memory_order_relaxed);
        if (r == write_.load(std::memory_order_acquire)) return false;
        const auto& slot = slots_[r % Slots];
        if (!fresh(slot.captureNs, nowNs)) {
            if (!currentLease(lease)) return false;
            return reject(Invalid::deadline);
        }
        const auto frames = slot.frames;
        const auto channels = slot.channels;
        const auto capture = slot.captureNs;
        const auto count = frames * channels;
        for (std::size_t i = 0; i < count; ++i) scratch.samples[i] = slot.samples[i];
        read_.store(r + 1u, std::memory_order_release);
        if (!currentLease(lease)) return false; // after reading
        scratch.captureNs = capture; scratch.frames = frames; scratch.channels = channels; scratch.lease = lease;
        return true;
    }

    bool authorizeOutput(const OutputBlock& scratch, std::uint64_t nowNs, bool monitorOnly,
                         bool routeOwnershipProven) noexcept {
        return monitorOnly && routeOwnershipProven && authorizeTransientOutput(scratch, nowNs);
    }

    // A caller must independently own and vet its transient audition destination.
    bool authorizeTransientOutput(const OutputBlock& scratch, std::uint64_t nowNs) noexcept {
        return scratch.frames != 0 && authorizeTransientOutput(scratch.lease, scratch.captureNs, nowNs);
    }

    // An assembled output carries the original lease and oldest source timestamp.
    bool authorizeTransientOutput(std::uint32_t lease, std::uint64_t captureNs, std::uint64_t nowNs) noexcept {
        if (!currentLease(lease)) return false;
        if (!fresh(captureNs, nowNs)) return reject(Invalid::deadline);
        return currentLease(lease); // immediately before output
    }

private:
    struct Slot {
        std::array<float, wire::maxFrames * 2u> samples{};
        std::uint64_t captureNs{};
        std::uint32_t frames{}, channels{};
    };
    // The pending bit belongs to windowsLease_, never to the first-cause state.
    static constexpr std::uint32_t drainBit = 1;
    static constexpr std::uint32_t reasonBits = 4;
    static constexpr std::uint32_t reasonMask = (1u << reasonBits) - 1u;
    static constexpr std::uint32_t maxEpoch = std::numeric_limits<std::uint32_t>::max() >> reasonBits;
    static bool enabled(std::uint32_t s) noexcept { return s != 0 && (s & reasonMask) == 0; }
    bool currentLease(std::uint32_t lease) const noexcept {
        if (!enabled(lease)) return false;
        if (!config_.discardWindowsBacklog) return state_.load(std::memory_order_acquire) == lease;
        return windowsLease_.load(std::memory_order_acquire) == lease
            && enabled(state_.load(std::memory_order_acquire));
    }
    static bool same(const wire::Identity& a, const wire::Identity& b) noexcept {
        return a.sessionLow == b.sessionLow && a.sessionHigh == b.sessionHigh
            && a.generation == b.generation && a.formatGeneration == b.formatGeneration;
    }
    bool fresh(std::uint64_t capture, std::uint64_t now) const noexcept {
        return now >= capture && now - capture <= config_.maximumAgeNs;
    }
    bool reject(Invalid reason) noexcept { invalidate(reason); return false; }

    Format config_{};
    wire::Identity prior_{};
    std::uint32_t epoch_{};
    std::uint64_t sequence_{}, nextFrame_{};
    std::array<Slot, Slots> slots_{};
    alignas(64) std::atomic<std::uint32_t> state_{static_cast<std::uint32_t>(Invalid::disconnected)};
    alignas(64) std::atomic<std::uint32_t> write_{}, read_{};
    alignas(64) std::atomic<std::uint32_t> windowsLease_{};
};
} // namespace kirin::app_compare
