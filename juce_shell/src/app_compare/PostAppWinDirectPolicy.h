#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace hypha::app_compare::win_direct
{
inline constexpr float reduced = 0.0001f;
// Each session has its own observed slider even when no common gain exists.
// Native events and readbacks of the same move share this one transition.
struct SliderObservation
{
    std::uint64_t beforeRead() const noexcept { return state.load(); }
    void readback (std::uint64_t previous, float value, std::atomic<std::uint64_t>& changes) noexcept
    {
        // Compare the event stamp as well as the level. Two events during
        // GetMasterVolume can bring the slider back to its starting level.
        if (value >= 0.f && value <= 1.f && level (previous) != bits (value)
            && state.compare_exchange_strong (previous, stamped (value))) changes.fetch_add (1);
    }
    void observe (float value, std::atomic<std::uint64_t>& changes) noexcept
    {
        if (value >= 0.f && value <= 1.f && level (state.exchange (stamped (value))) != bits (value))
            changes.fetch_add (1);
    }
private:
    static std::uint32_t bits (float value) noexcept
    {
        static_assert (sizeof (value) == sizeof (std::uint32_t));
        if (value == 0.f) return 0;
        std::uint32_t result;
        std::memcpy (&result, &value, sizeof result);
        return result;
    }
    static std::uint32_t level (std::uint64_t word) noexcept { return static_cast<std::uint32_t> (word); }
    std::uint64_t stamped (float value) noexcept
    {
        return (std::uint64_t { next.fetch_add (1, std::memory_order_relaxed) } << 32) | bits (value);
    }
    std::atomic<std::uint32_t> next { 1 };
    std::atomic<std::uint64_t> state { bits (reduced) };
};

struct Process
{
    std::uint32_t pid {};
    std::uint64_t birth {};
    bool valid() const noexcept { return pid > 1 && birth != 0; }
    bool same (Process other) const noexcept
    {
        return valid() && pid == other.pid && birth == other.birth;
    }
};

// Windows names one process for a session: its only one, or for a session that
// an app opened for several processes (AUDCLNT_S_NO_SINGLE_PROCESS) its creator.
// That app's slider moves the whole session, so a creator inside the chosen tree
// is enough to lower it, and one outside the tree is another app's session. It
// never makes the list of the others unreadable: Media Player has such a session.
inline constexpr long noSingleProcess = 0x0889000DL;
inline bool namesOwner (long result) noexcept { return result == 0 || result == noSingleProcess; }

// Windows keeps a session's level per app and device and gives it to the app's next
// session too. An app that quits while lowered therefore starts again at `reduced`.
// A session instance is "<that app on that device>%b<process>", and "...%b#" for a
// session that the app opened for several processes (Media Player: every start alike).
inline std::size_t applicationLength (const std::string& instance, std::uint32_t pid)
{
    const auto before = [&] (const std::string& tail) -> std::size_t
    {
        return instance.size() > tail.size() && instance.compare (instance.size() - tail.size(), tail.size(), tail) == 0
            ? instance.size() - tail.size() : 0;
    };
    const auto one = before ("%b" + std::to_string (pid));
    return one != 0 ? one : before ("%b#");
}
inline bool sameApplication (const std::string& a, std::uint32_t aPid, const std::string& b, std::uint32_t bPid)
{
    const auto length = applicationLength (a, aPid);
    return length != 0 && length == applicationLength (b, bPid) && a.compare (0, length, b, 0, length) == 0;
}
// `wait`: nothing proves yet which level the app will start with next.
enum class Reopened { wait, restore, settled };
inline Reopened reopened (Process recorded, Process current, float volume) noexcept
{
    if (! recorded.valid() || ! current.valid() || ! (volume >= 0.f && volume <= 1.f)) return Reopened::wait;
    if (volume == reduced) return Reopened::restore;
    return current.birth > recorded.birth ? Reopened::settled : Reopened::wait; // the user's or our own later level
}

// The process ID alone, a display name, or the ranking hint is insufficient.
inline bool eligible (bool single, bool inTree, bool active, bool muted, float volume) noexcept
{
    return single && inTree && active && ! muted && volume > reduced && volume <= 1.f;
}

enum class Recovery { retain, discard, restore };
inline Recovery decision (Process recorded, Process current, bool single, bool exactSession,
                          bool externallyChanged, float volume, float prior) noexcept
{
    if (! single || ! exactSession || ! recorded.same (current)
        || ! (prior > reduced && prior <= 1.f) || ! (volume >= 0.f && volume <= 1.f))
        return Recovery::retain;
    if (externallyChanged || volume != reduced) return Recovery::discard;
    return Recovery::restore;
}

// The app is heard from the speakers although nothing confirms that Hypha lowered
// it. A lowered session cannot return more than `reduced`.
struct DirectLeak
{
    static constexpr std::uint64_t limitMs = 1500, gapMs = 500;
    static bool sounds (const unsigned char* pcm, std::uint32_t frames) noexcept
    {
        if (! pcm) return false;
        for (std::uint32_t i = 0; i < frames; ++i, pcm += 2 * sizeof (float))
        {
            float pair[2];
            std::memcpy (pair, pcm, sizeof pair);
            if (std::abs (pair[0]) > 2.f * reduced || std::abs (pair[1]) > 2.f * reduced) return true;
        }
        return false;
    }
    void observe (std::uint64_t now, bool sound, bool lowered) noexcept
    {
        if (lowered) { heard = false; return; }
        if (! sound) return;
        if (! heard || now - last > gapMs) since = now;
        heard = true;
        last = now;
    }
    bool playing (std::uint64_t now) const noexcept
    { return heard && now - last <= gapMs && now - since >= limitMs; }
private:
    std::uint64_t since {}, last {};
    bool heard {};
};

// Never multiply a packet from before the readback. In particular a delayed
// full-scale buffer must not be interpreted as -80 dB program material.
inline float inverse (float verified, bool muted, std::uint64_t first, std::uint64_t stamp) noexcept
{
    if (muted || ! first || stamp < first || ! (verified >= reduced && verified <= 1.f)) return 1.f;
    return 1.f / verified;
}
// A factor of one can be a fallback rather than a verified unity correction.
inline bool observedCompensation (float current, std::uint64_t first, std::uint64_t last,
                                  std::uint64_t packet, float applied) noexcept
{
    return first && packet >= first && packet <= last && current >= reduced && current <= 1.f
        && applied == inverse (current, false, first, packet);
}
// Select one gain for the whole packet before any chunk is written. A
// stale or excessive inverse is neutralized, never replaced by clipping.
inline float safePacketFactor (const unsigned char* source, std::uint32_t frames, float requested) noexcept
{
    if (! source || ! (requested > 1.f && requested <= 1.f / reduced)) return 1.f;
    for (std::uint32_t i = 0; i < frames; ++i)
    {
        float pair[2];
        std::memcpy (pair, source, sizeof pair);
        for (const float sample : pair)
        {
            const float corrected = sample * requested;
            if (! std::isfinite (corrected) || std::abs (corrected) > 1.25f) return 1.f;
        }
        source += sizeof pair;
    }
    return requested;
}
inline bool correct (unsigned char* destination, const unsigned char* source,
                     std::uint32_t frames, float factor) noexcept
{
    if (! source || ! destination || ! frames || ! (factor >= 1.f && factor <= 1.f / reduced))
        return false;
    for (std::uint32_t i = 0; i < frames; ++i)
    {
        float pair[2];
        std::memcpy (pair, source, sizeof pair);
        for (auto& x : pair)
        {
            x *= factor;
            // The capture producer already chose a packet-wide fallback.
            // Reject non-finite origin PCM; downstream still owns TP protection.
            if (! std::isfinite (x) || (factor > 1.f && std::abs (x) > 1.25f)) return false;
        }
        std::memcpy (destination, pair, sizeof pair);
        source += sizeof pair;
        destination += sizeof pair;
    }
    return true;
}
}
