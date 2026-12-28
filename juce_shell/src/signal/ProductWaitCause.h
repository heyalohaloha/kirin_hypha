#pragma once
#include <array>
#include <atomic>
#include <cstdint>

// Why a stopped AUTO / SIGNAL offer or take was withdrawn. The latches feed the
// local opt-in diagnostic; `endBook` keeps one cause per run for the screen and
// the saved file. No permission is derived from either.
// The numbers are also used by Rust (measure_signal_end_cause.rs): append only.
namespace hypha::signal_product::wait_cause
{
enum class Cause : std::uint8_t
{
    none,
    // POST registry: one pair was revoked.
    receiptGap, detached, ownerClosed, continuity, witness, bodyCallbackGap, bodyWitness, bodyExpired,
    reentry, blockShape, observingGap, observingInput, renderClock, takeLimit, preWithheld, captureLost, chainSounds, nextStage, userStop, pressRefused,
    // POST registry: a ready offer stopped being ready.
    callbackGap, serviceGap, preNotReady,
    // Either side's endpoint.
    evidenceStale, passiveUnstable, requestChanged, hostChanged,
    // What the audio blocks showed instead of a plain gap.
    passivePlaying, passiveOffline, passiveRecordOrBypass, passiveShape,
    // Native releases of the processor.
    offlineRender, formatChange, released, stateRestored, destroyed, modeChanged, planChanged, pairChanged, noAudioPath,
    // The other plug-in of the pair, or the registry.
    preSide, ownerExpired, peersChanged,
    // Rust ends a take on its own.
    startExpired, preRejected, continuationExpired, continuationLost, captureInvalid, postReturnedFirst,
    signalNotReturned, returnTooLoud, delayChanged, measurementRejected,
    qualificationFailed,
    // Too many other takes still protect an output: this one may not start.
    tooManyMuted,
};

constexpr const char* word (Cause cause) noexcept
{
    switch (cause)
    {
        case Cause::none: return "none";
        case Cause::receiptGap: return "receipt_gap";
        case Cause::detached: return "endpoint_detached";
        case Cause::ownerClosed: return "owner_closed";
        case Cause::continuity: return "witness_continuity";
        case Cause::witness: return "witness_lost";
        case Cause::bodyCallbackGap: return "body_wait_callback_gap";
        case Cause::bodyWitness: return "body_wait_witness";
        case Cause::bodyExpired: return "body_wait_expired";
        case Cause::reentry: return "callback_reentry";
        case Cause::blockShape: return "block_shape";
        case Cause::observingGap: return "observing_gap";
        case Cause::observingInput: return "observing_input";
        case Cause::renderClock: return "render_clock";
        case Cause::takeLimit: return "take_limit";
        case Cause::preWithheld: return "pre_withheld";
        case Cause::captureLost: return "capture_lost";
        case Cause::chainSounds: return "chain_still_sounds";
        case Cause::nextStage: return "next_stage_refused";
        case Cause::userStop: return "user_stop";
        case Cause::pressRefused: return "press_refused";
        case Cause::callbackGap: return "callback_gap";
        case Cause::serviceGap: return "service_gap";
        case Cause::preNotReady: return "pre_not_ready";
        case Cause::evidenceStale: return "evidence_stale";
        case Cause::passiveUnstable: return "passive_unstable";
        case Cause::requestChanged: return "request_changed";
        case Cause::hostChanged: return "host_changed";
        case Cause::passivePlaying: return "passive_playing";
        case Cause::passiveOffline: return "passive_offline";
        case Cause::passiveRecordOrBypass: return "passive_record_or_bypass";
        case Cause::passiveShape: return "passive_shape";
        case Cause::offlineRender: return "offline_render";
        case Cause::formatChange: return "format_change";
        case Cause::released: return "released";
        case Cause::stateRestored: return "state_restored";
        case Cause::destroyed: return "destroyed";
        case Cause::modeChanged: return "mode_changed";
        case Cause::planChanged: return "plan_changed";
        case Cause::pairChanged: return "pair_changed";
        case Cause::noAudioPath: return "no_audio_path";
        case Cause::preSide: return "pre_side";
        case Cause::ownerExpired: return "owner_expired";
        case Cause::peersChanged: return "peers_changed";
        case Cause::startExpired: return "start_expired";
        case Cause::preRejected: return "pre_rejected";
        case Cause::continuationExpired: return "continuation_expired";
        case Cause::continuationLost: return "continuation_lost";
        case Cause::captureInvalid: return "capture_invalid";
        case Cause::postReturnedFirst: return "post_returned_first";
        case Cause::signalNotReturned: return "signal_not_returned";
        case Cause::returnTooLoud: return "return_too_loud";
        case Cause::delayChanged: return "delay_changed";
        case Cause::measurementRejected: return "measurement_rejected";
        case Cause::qualificationFailed: return "qualification_failed";
        case Cause::tooManyMuted: return "too_many_muted";
    }
    return "none";
}

// First cause wins until the message thread takes it. Lock-free, safe on the
// audio thread. `ms` is the age or gap that tripped, or 0.
class Latch
{
    static_assert (std::atomic<std::uint64_t>::is_always_lock_free);
    std::atomic<std::uint64_t> value {};
public:
    void note (Cause cause, std::uint64_t ms = 0) noexcept
    {
        std::uint64_t empty = 0;
        constexpr std::uint64_t limit = (std::uint64_t (1) << 56) - 1;
        value.compare_exchange_strong (empty, (std::uint64_t (cause) << 56) | (ms < limit ? ms : limit));
    }
    struct Note { Cause cause; std::uint64_t ms; };
    Note take() noexcept
    {
        const auto raw = value.exchange (0);
        return { static_cast<Cause> (raw >> 56), raw & ((std::uint64_t (1) << 56) - 1) };
    }
};

// One cause per run (ProductPair action), kept after the diagnostic has taken its
// One cause per run (ProductPair action), kept after the diagnostic has taken its
// latches, with how late that take's callbacks came at worst (ms, 0 if unknown).
// The first note wins. One atomic word; lock-free, safe on the audio thread.
class Book
{
    std::array<std::atomic<std::uint64_t>, 32> slots {};
    static constexpr std::uint64_t mask = (std::uint64_t (1) << 40) - 1;
    std::uint64_t read (std::uint64_t action) const noexcept
    {
        const auto value = slots[action % slots.size()].load();
        return action && (value >> 24) == (action & mask) ? value : 0;
    }
public:
    // `channels`: for signalNotReturned, 1 left, 2 right, 3 both (0 not known).
    void note (std::uint64_t action, Cause cause, std::uint64_t lateMs = 0, unsigned channels = 0) noexcept
    {
        if (! action || cause == Cause::none) return;
        const auto late = lateMs < 0xffff ? lateMs : 0xffff;
        const auto value = ((action & mask) << 24) | (late << 8) | std::uint64_t (cause) | (std::uint64_t (channels & 3u) << 6);
        auto& slot = slots[action % slots.size()];
        auto prior = slot.load();
        // Audio thread: a fixed number of tries. Losing them only loses the diagnostic.
        for (int tries = 0; tries < 8 && (prior >> 24) != (action & mask); ++tries)
            if (slot.compare_exchange_strong (prior, value)) return;
    }
    // POST's own endpoint only. "pre_side" says who spoke first, not why: PRE runs before
    // POST in the chain, so a change of the whole DAW reaches PRE first. Where POST then
    // sees for itself what changed, that cause takes its place. One exchange, no retry.
    void refinePreSide (std::uint64_t action, Cause cause) noexcept
    {
        switch (cause)
        {
            case Cause::evidenceStale: case Cause::hostChanged: case Cause::passivePlaying:
            case Cause::passiveOffline: case Cause::passiveRecordOrBypass: case Cause::passiveShape:
            case Cause::offlineRender: case Cause::formatChange: case Cause::released:
            case Cause::stateRestored: case Cause::destroyed: case Cause::noAudioPath: break;
            default: return; // no weaker word, and nothing the user did afterwards
        }
        auto prior = read (action);
        if (static_cast<Cause> (prior & 0xff) != Cause::preSide) return;
        slots[action % slots.size()].compare_exchange_strong (prior,
            (prior & ~std::uint64_t (0xff)) | std::uint64_t (cause));
    }
    static_assert (static_cast<unsigned> (Cause::tooManyMuted) < 64);
    Cause find (std::uint64_t action) const noexcept { return static_cast<Cause> (read (action) & 0x3f); }
    std::uint8_t channels (std::uint64_t action) const noexcept
    { return static_cast<std::uint8_t> ((read (action) >> 6) & 3); }
    std::uint32_t lateMs (std::uint64_t action) const noexcept
    { return static_cast<std::uint32_t> ((read (action) >> 8) & 0xffff); }
};

inline Book endBook; // POST module only is read
inline Latch registryLatch; // POST module's pair registry
inline Latch endpointLatch; // this plug-in binary's own endpoint
// Which condition of the stopped pair window broke it first (diagnostic only).
enum class WindowEdge : std::uint8_t
{ none, position, tickBack, gap, unfinished, processing, sequence, shape, reentry };
inline constexpr const char* windowEdgeWord (WindowEdge edge) noexcept
{
    constexpr const char* words[] { "none", "position", "tick_back", "gap_100ms", "unfinished", "processing",
                                    "sequence", "shape", "reentry" };
    return words[static_cast<unsigned> (edge) < 9 ? static_cast<unsigned> (edge) : 0];
}
inline std::atomic<std::uint8_t> windowEdge {}; // the audio thread stores once per broken window
inline constexpr std::uint64_t ageMs (std::uint64_t now, std::uint64_t then) noexcept
{ return then && now >= then ? (now - then) / 1000000 : 0; }
}
