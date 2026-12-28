#pragma once
#include "AutoRunComparison.h"
#include <set>
#include <utility>

namespace hypha::measure_face::auto_comparison
{
enum class Source { none, ordinaryObserved, previousExplicitRead };
struct Episode
{
    std::uint64_t measuredRun {}, pairEpoch {};
    bool operator< (const Episode& x) const noexcept
    { return std::tie (measuredRun,pairEpoch) < std::tie (x.measuredRun,x.pairEpoch); }
};

struct Lineage
{
    Source source {};
    std::uint64_t domain {}, logicalRun {};
    // Incoming typed read evidence, never file-open acknowledgement or parsed label.
    bool readerVerified {}, completeEpisodes {};
    std::vector<Episode> episodes;
};
struct ReadOnlyRun { Run values; Lineage origin; };

enum class Availability { ready, sameLineage, previousReadOnly, noIndependentRows };

struct ReadOnlyComparison
{
    Availability availability {Availability::noIndependentRows};
    Result display;
};

inline bool episodesKnown (const Lineage& input)
{
    if (! input.completeEpisodes || input.episodes.empty()) return false;
    std::set<Episode> unique;
    for (const auto e : input.episodes)
        if (! e.measuredRun || ! e.pairEpoch || ! unique.insert (e).second) return false;
    return true;
}

inline ReadOnlyComparison compareReadOnly (const ReadOnlyRun& a, const ReadOnlyRun& b)
{
    using A = Availability;
    const auto& x = a.origin;
    const auto& y = b.origin;
    const auto known = [] (Source s) { return s == Source::ordinaryObserved || s == Source::previousExplicitRead; };
    if (! known (x.source) || ! known (y.source)) return {};
    const bool historical = x.source == Source::previousExplicitRead || y.source == Source::previousExplicitRead;
    if (! x.domain || x.domain != y.domain || ! x.logicalRun || ! y.logicalRun)
        return { historical ? A::previousReadOnly : A::noIndependentRows, {} };
    if (! a.values.completed || ! b.values.completed) return { historical ? A::previousReadOnly : A::noIndependentRows, {} };
    if ((x.source == Source::ordinaryObserved && a.values.id != x.logicalRun)
        || (y.source == Source::ordinaryObserved && b.values.id != y.logicalRun)) return {};
    if (historical && ((x.source == Source::previousExplicitRead && ! x.readerVerified)
        || (y.source == Source::previousExplicitRead && ! y.readerVerified)
        || ! episodesKnown (x) || ! episodesKnown (y))) return { A::previousReadOnly, {} };
    // A later seal with a different trial ID is still the same logical result.
    if (x.logicalRun == y.logicalRun) return { A::sameLineage, {} };
    if (historical)
    {
        std::set<Episode> left (x.episodes.begin(), x.episodes.end());
        for (const auto& e : y.episodes)
            if (left.count (e)) return { A::sameLineage, {} };
    }
    using Count = std::map<std::uint64_t, unsigned>;
    const auto countBy = [] (const Run& r, auto member) {
        Count counts;
        for (const auto& point : r.ordinary)
            if (point.*member) ++counts[point.*member];
        return counts;
    };
    const auto aTakes = countBy (a.values, &Observation::take);
    const auto bTakes = countBy (b.values, &Observation::take);
    const auto aItems = countBy (a.values, &Observation::ordinal);
    const auto bItems = countBy (b.values, &Observation::ordinal);
    const auto unsharedRows = [] (const Run& original, const Count& localProofs, const Count& otherProofs, const Count& items) {
        auto filtered = original; // editor-owned copy only; do not touch save or current snapshot
        for (auto& p : filtered.ordinary)
            if (! p.take || ! p.ordinal || localProofs.at (p.take) != 1 || items.at (p.ordinal) != 1
                || otherProofs.count (p.take)) p.value.reset();
        return filtered;
    };
    const auto left = unsharedRows (a.values, aTakes, bTakes, aItems);
    const auto right = unsharedRows (b.values, bTakes, aTakes, bItems);
    auto display = compare (left, right);  // full stimulus key and original unit; no zero for missing
    const auto state = display.state == Result::State::sameRun ? A::sameLineage
        : display.state == Result::State::ready && ! display.rows.empty() ? A::ready : A::noIndependentRows;
    return { state, std::move (display) };
}
}
