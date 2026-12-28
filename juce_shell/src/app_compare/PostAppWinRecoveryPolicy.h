#pragma once
// Portable rules for putting a lowered Windows session volume back. No COM here:
// tests/win_volume_journal_policy_test.cpp runs them on every platform.
#include "PostAppWinDirectPolicy.h"
#include <cstddef>

namespace hypha::app_compare::win_direct
{
// The value Hypha wrote, or its neighbour after a round trip through the mixer.
inline bool nearReduced (float volume) noexcept
{
    return volume >= std::nextafter (reduced, 0.f) && volume <= std::nextafter (reduced, 1.f);
}
inline std::uint64_t fnv1a64 (const std::string& bytes) noexcept
{
    std::uint64_t hash = 0xcbf29ce484222325ull;
    for (const unsigned char byte : bytes) { hash ^= byte; hash *= 0x100000001b3ull; }
    return hash;
}
inline const std::string sealTag = "\nfnv1a64:";
inline std::string sealed (const std::string& body)
{
    static constexpr char digits[] = "0123456789abcdef";
    std::string hex (16, '0');
    auto hash = fnv1a64 (body);
    for (int i = 15; i >= 0; --i, hash >>= 4) hex[static_cast<std::size_t> (i)] = digits[hash & 15];
    return body + sealTag + hex;
}
// False only when a seal is present and wrong. A file of the old form has none.
inline bool unseal (const std::string& text, std::string& body, bool& hadSeal)
{
    const auto at = text.rfind (sealTag);
    hadSeal = at != std::string::npos;
    body = hadSeal ? text.substr (0, at) : text;
    return ! hadSeal || sealed (body) == text;
}
// A later session may be raised only if its process started after the recorded
// one ended. When that end is unknown, after the record was written.
inline std::uint64_t laterLine (std::uint64_t ended, std::uint64_t written, std::uint64_t birth) noexcept
{
    return ended != 0 ? ended : written != 0 ? written : birth;
}
inline bool startedLater (Process current, std::uint64_t line) noexcept
{
    return current.valid() && current.birth > line;
}
// Two lowered candidates: nothing says which one Hypha turned down.
enum class Fresh { none, raise, byHand };
inline Fresh freshChoice (std::size_t loweredCandidates) noexcept
{
    return loweredCandidates == 0 ? Fresh::none : loweredCandidates == 1 ? Fresh::raise : Fresh::byHand;
}
// A record that no longer needs a write. `held`: another record of this app was
// restored, so what a session shows now says nothing about this one.
inline bool obsolete (bool onlyRecordOfApp, bool held, bool seenAtRecordedLevel, bool seenAtOtherLevel) noexcept
{
    return ! held && (seenAtRecordedLevel || (seenAtOtherLevel && onlyRecordOfApp));
}
// A record that is not restored is never dropped; without room, nothing is lowered.
inline constexpr std::size_t recordLimit = 32;
inline bool recordsFit (std::size_t active, std::size_t owed) noexcept
{
    return active <= recordLimit && owed <= recordLimit - active;
}
// Sessions of the chosen app at different volumes give no common gain.
struct MixedGain
{
    static constexpr std::uint64_t limitMs = 1000;
    bool observe (std::uint64_t nowMs, bool differs) noexcept
    {
        if (! differs) { running = false; return false; }
        if (! running) { running = true; since = nowMs; }
        return nowMs - since >= limitMs;
    }
private:
    std::uint64_t since {};
    bool running {};
};
}
