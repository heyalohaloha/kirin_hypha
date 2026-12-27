#pragma once
#include "ProductSignalApi.h"
#include "ProductEvidenceGrace.h"
#include <atomic>
#include "CallbackFresh.h"
#include <array>
#include <chrono>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>
namespace hypha::signal_product
{
// Why an observer stopped proving silence. Diagnostic only: it never changes a decision.
namespace witness_why
{
inline constexpr Word heard = 1, gap = 2, render = 4, position = 8, transport = 16, recording = 32,
    busy = 64, offline = 128, bypass = 256, input = 512, facts = 1024, prepare = 2048, shape = 4096,
    interval = 8192, collision = 16384, stale = 32768, future = 65536, torn = 131072, gone = 262144;
}
struct WitnessDiagnosis
{
    Word bits {}, gapMs {}, staleMs {}, intervals {};
    std::int64_t renderDelta {}, positionDelta {};
    std::uint8_t route {}; // EndpointIdentity route of the observer
    bool post {};
    const char* peer {}; // observed / others / late
};
// The first unread record wins; the message thread drains it into the opt-in log.
class WitnessLatch
{
    std::mutex mutex;
    std::optional<std::pair<WitnessDiagnosis, Word>> held;
public:
    void note (const WitnessDiagnosis& d, Word now)
    { const std::lock_guard<std::mutex> lock (mutex); if (! held) held.emplace (d, now); }
    std::optional<std::pair<WitnessDiagnosis, Word>> take()
    { const std::lock_guard<std::mutex> lock (mutex); auto out = held; held.reset(); return out; }
};
inline WitnessLatch witnessLatch;

// Observation belongs to another actual Hypha. No audio buffer, pointer or
// replayable receipt is exported from an instance; only interval facts.
class LeakWitness final
{
    std::atomic<Word> token {}, version {}, start {}, end {}, stamp {}, unsafeUntil {};
    std::atomic<Word> collision {}, interval {};
    // No sample coordinates. One hit after pinning remains visible even
    // if many non-matching blocks pass before the next service poll.
    std::atomic<Word> relativeTick {}, hitEpoch {}, hitTick {};
    // Last block with sound. Stored before the writer lock, so a reader needs
    // no interval number and a busy one loses nothing.
    std::atomic<Word> heardTick {};
    // The latest block that broke an interval (values only; read by the control thread).
    std::atomic<Word> breakBits {}, breakGapMs {};
    std::atomic<std::int64_t> breakRender {}, breakPosition {};
    std::atomic<std::uint8_t> peerRoute {};
    std::atomic<bool> peerPost {};
    // A reader that meets the writer reads again. A writer the system set aside in the middle
    // of one block needs a few milliseconds: only control threads read here, so they give it
    // those (20 x 0.25 ms). No consistent pair of reads by then is the same refusal as before.
    static constexpr int readAttempts = 64, readWaits = 20;
    template <typename Result, typename Read>
    Result stable (Result refused, Read read) const noexcept
    {
        for (int attempt = 0; attempt < readAttempts + readWaits; ++attempt)
        {
            const auto v = version.load();
            if (! (v & 1))
            {
                const auto result = read (v);
                if (version.load() == v) return result;
            }
            if (attempt < readAttempts) std::this_thread::yield();
            else std::this_thread::sleep_for (std::chrono::microseconds (250));
        }
        return refused;
    }
    void noteBreak (Word bits, const NativeBlockFacts&, Word previous, std::int64_t renderDelta) noexcept;
    // Only accessed by the writer while holding writer; a change starts
    // a new interval even when numerical sample positions overlap.
    Word preparation {}, source {}, relativeShape {};
    std::int64_t stoppedAt {};
    std::atomic_flag writer = ATOMIC_FLAG_INIT;
public:
    bool bind (Word serial) noexcept;
    void describePeer (std::uint8_t route, bool post) noexcept { peerRoute.store (route); peerPost.store (post); }
    // bits == 0: nothing wrong with this observer for that pinned interval.
    WitnessDiagnosis diagnose (Word serial, Word pinned, Word now, bool relative) const noexcept;
    void unbind (Word serial) noexcept;
    void observe (Word serial, const NativeBlockFacts&, WitnessObservation) noexcept;
    Word epoch (Word serial) const noexcept;
    bool heardSince (Word serial, Word pinned) const noexcept
    { return pinned && token.load() == serial && hitEpoch.load() > pinned; }
    WitnessObservation current (Word serial, Word now) const noexcept;
    // Audio thread: single loads, no retry and no wait. quiet means the same observer is still
    // here, heard from within 100 ms, and nothing broke or leaked in the pinned interval.
    WitnessObservation lapse (Word serial, Word pinned, Word now, bool relative) const noexcept
    {
        using O = WitnessObservation;
        if (token.load() != serial || collision.load() == serial) return O::invalid;
        if (pinned && hitEpoch.load() > pinned) return O::heard;
        if (pinned && interval.load() != pinned) return O::invalid;
        const auto written = relative ? relativeTick.load() : stamp.load();
        const auto hit = relative ? hitTick.load() : 0;
        if (hit && (hit >= now || now - hit < 100000000)) return O::heard;
        return written && (written >= now || now - written < 100000000) ? O::quiet : O::invalid;
    }
    bool sounding (Word serial, Word now) const noexcept
    {
        const auto heard = heardTick.load();
        return token.load() == serial && heard && heard <= now && now - heard < 100000000;
    }
    bool heardFrom (Word serial, Word from) const noexcept
    { return from && token.load() == serial && heardTick.load() >= from; }
    Word lastHeard (Word serial) const noexcept { return token.load() == serial ? heardTick.load() : 0; }
    WitnessObservation positiveOnly (Word serial, Word pinned, Word now) const noexcept;
    WitnessObservation observation (Word serial, Word from, Word until, Word now) const noexcept;
    // Where the observer's own native count stood after its latest usable block. {} when the DAW
    // is not calling it now or gives no count.
    struct Clock { Word tick {}, end {}; };
    Clock clock (Word serial, Word now) const noexcept
    {
        return stable (Clock {}, [&] (Word) -> Clock
        {
            const Clock c { stamp.load(), end.load() };
            const bool fresh = serial && token.load() == serial && c.tick && c.tick <= now && now - c.tick < 100000000;
            return fresh ? c : Clock {};
        });
    }
};
class WitnessBank final
{
    std::array<LeakWitness, 256> cells;
public:
    using Key = std::pair<std::uint32_t, Word>;
    using Epochs = std::array<Word, 256>;
    struct Group
    {
        std::vector<Key> observed;
        // Every other live POST in this process may only report a leak: sound it hears
        // after it was first found without sound (epochs holds that tick). Only a POST
        // that is really sounding then is left out. Unreadable never means "has sound".
        std::vector<Key> others;
        // Registered while this pair existed, watched from the tick of registration.
        // settle() moves that tick past sound that cannot be our signal.
        std::vector<std::pair<Key, Word>> late;
        bool lateLeak {}; // one of them heard sound while our signal could be out
        Key lateKey { UINT32_MAX, 0 };
        bool master {};
        Epochs epochs {}; // pinned by the registry only; a new interval cannot heal an old command
        bool relative {};
        WitnessObservation expected() const noexcept
        {
            if (relative && ! observed.empty()) return WitnessObservation::unsynchronised;
            return master ? WitnessObservation::quiet : WitnessObservation::unobserved;
        }
    };
    static constexpr auto missing = UINT32_MAX;
    std::uint32_t install (Word serial, std::uint8_t route = 0, bool post = false) noexcept;
    // The first observer that does not prove silence now. Control thread only.
    std::optional<WitnessDiagnosis> diagnose (const Group&, Word now) const noexcept;
    void remove (Key) noexcept;
    LeakWitness::Clock clock (Key key, Word now) const noexcept
    { return key.first < cells.size() ? cells[key.first].clock (key.second, now) : LeakWitness::Clock {}; }
    void observe (Key, const NativeBlockFacts&, WitnessObservation) noexcept;
    // Audio thread: one required observer, or one that may only report a leak.
    WitnessObservation lapse (Key key, Word pinned, Word now, bool relative) const noexcept
    { return key.first < cells.size() ? cells[key.first].lapse (key.second, pinned, now, relative) : WitnessObservation::invalid; }
    bool leaked (Key key, Word from) const noexcept
    { return key.first < cells.size() && cells[key.first].heardFrom (key.second, from); }
    bool pin (Group&) const noexcept;
    void addLate (Group&, Key, Word now) const;
    // First and latest block of the run that carried the test signal (0: none yet).
    void settle (Group&, Word firstSound, Word lastSound) const noexcept;
    bool otherHeard (const Group&) const noexcept;
    WitnessObservation current (const Group&, Word now) const noexcept;
    WitnessObservation observation (const Group&, Word from, Word until, Word now) const noexcept;
};
}
