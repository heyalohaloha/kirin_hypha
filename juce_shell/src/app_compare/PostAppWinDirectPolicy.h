#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

namespace hypha::app_compare::win_direct
{
inline constexpr float reduced = 0.0001f;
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

// AUDCLNT_S_NO_SINGLE_PROCESS returns the *creator*, not the membership.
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
