#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace hypha::measure_backup
{
enum class Terminal { none, completed, interrupted };
enum class Receipt { none, failed, jsonOnly, both };

struct Snapshot
{
    std::uint64_t take {}, file {};
    unsigned observed {};
    Terminal terminal {};
};

inline bool needsSnapshot (Snapshot s, std::uint64_t submitted) noexcept
{
    return s.take && s.file && s.observed && s.file != submitted && s.terminal != Terminal::none;
}

inline bool canRecover (Receipt files) noexcept { return files == Receipt::both; }

enum class RecoveryScan { defer, none, offer };
inline RecoveryScan recoveryScan (bool showingCurrentAuto, bool activeAuto, bool found, bool currentSaved) noexcept
{
    if (! showingCurrentAuto || activeAuto) return RecoveryScan::defer;
    return found && ! currentSaved ? RecoveryScan::offer : RecoveryScan::none;
}

struct Entry
{
    std::string tag;
    bool jsonReady {}, csvReady {};
    bool saved {};   // this exact result already reached a file the user chose
    bool held {};    // the instance that measured it is still running
    bool unowned {}; // no record of who measured it: kept, never offered
};

inline bool ownTag (const std::string& tag)
{
    // Only normal form "auto-<fixed width decimal time>-<uuid without separators>".
    if (tag.size() != 58 || tag.compare (0, 5, "auto-") != 0 || tag[25] != '-') return false;
    return std::all_of (tag.begin() + 5, tag.begin() + 25, [] (char c) { return c >= '0' && c <= '9'; })
        && std::all_of (tag.begin() + 26, tag.end(), [] (char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        });
}

// The newest backup is offered first and kept longest, by the time in its name.
// After the computer's clock went back, that time continues from the newest one.
inline std::string nextTime (std::uint64_t now, const std::vector<Entry>& existing)
{
    auto time = std::to_string (now);
    time.insert (0, 20 - time.size(), '0');
    for (const auto& entry : existing)
    {
        if (! ownTag (entry.tag)) continue;
        auto next = entry.tag.substr (5, 20);
        auto digit = next.rbegin();
        while (digit != next.rend() && *digit == '9') *digit++ = '0';
        if (digit == next.rend()) continue; // no later name exists
        ++*digit;
        time = std::max (time, next);
    }
    return time;
}

// The worker enumerates only final, ordinary files in its dedicated result
// directory. Partial and unknown entries are never deletion targets.
inline std::vector<std::string> recoverable (const std::vector<Entry>& candidates)
{
    std::vector<std::string> tags;
    for (const auto& entry : candidates)
        if (entry.jsonReady && entry.csvReady && ownTag (entry.tag))
            tags.push_back (entry.tag);
    std::sort (tags.begin(), tags.end(), std::greater<std::string>{});
    tags.erase (std::unique (tags.begin(), tags.end()), tags.end());
    return tags;
}

// Offered to the user: only what was never saved and whose instance is gone.
inline std::vector<std::string> offerable (const std::vector<Entry>& candidates)
{
    std::vector<Entry> left;
    for (const auto& entry : candidates)
        if (! entry.saved && ! entry.held && ! entry.unowned)
            left.push_back (entry);
    return recoverable (left);
}

inline std::vector<std::string> pruneAfterSuccessfulWrite (const std::vector<Entry>& candidates, Receipt receipts)
{
    constexpr std::size_t retained = 10;
    if (! canRecover (receipts)) return {};
    auto tags = recoverable (candidates);
    if (tags.size() <= retained) return {};
    const auto excess = tags.size() - retained;
    std::vector<std::string> removed;
    // Saved copies go first, then the oldest. A live instance's backup is never removed.
    for (const bool savedPass : { true, false })
        for (auto tag = tags.rbegin(); tag != tags.rend() && removed.size() < excess; ++tag)
        {
            const auto entry = std::find_if (candidates.begin(), candidates.end(),
                [&] (const Entry& e) { return e.tag == *tag; });
            if (! entry->held && entry->saved == savedPass) removed.push_back (*tag);
        }
    return removed;
}
}
