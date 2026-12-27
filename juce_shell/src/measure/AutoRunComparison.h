#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace hypha::measure_face::auto_comparison
{
enum class Category { delay, amplitude, dynamics, distortion, stereo, loudness };
enum class Unit { samples, dB, dBc, LU, percent };
struct Condition
{
    std::string host, wrapper;
    unsigned rate {}, buffer {};
    std::uint64_t calibration {};
    bool operator== (const Condition& x) const
    {
        return std::tie (host,wrapper,rate,buffer,calibration) == std::tie (x.host,x.wrapper,x.rate,x.buffer,x.calibration);
    }
};
struct Key
{
    unsigned recipe {}, focus {}, repeats {};
    std::string channel;
    Category category {};
    Unit unit {};
    double hz {}, level {};
    std::uint64_t frames {};
    unsigned waveform {};
    std::optional<double> measuredPreDbfs {}; // STATIC uses actual PRE, not only the commanded level
    bool operator<(const Key& x) const
    {
        return std::tie (recipe,focus,repeats,channel,category,unit,hz,level,frames,waveform,measuredPreDbfs)
             < std::tie (x.recipe,x.focus,x.repeats,x.channel,x.category,x.unit,x.hz,x.level,x.frames,x.waveform,x.measuredPreDbfs);
    }
};
struct Observation
{
    Key key;
    std::uint64_t ordinal {}, take {};
    std::optional<double> value; // absent / varying / bound is never the number zero
};
struct Run
{
    std::uint64_t id {};
    Condition condition;
    bool completed {};
    std::vector<Observation> ordinary;
};
// Creating a row does not assert an extra measurement. Deltas are in the
// original unit and only for independently retained ordinary values.
struct Compared { Key key; double a, b, delta; };
struct Card { Category category; std::size_t matched {}, unavailable {}; };
struct Result
{
    enum class State { invalid, sameRun, differentCondition, ready };
    State state = State::invalid;
    std::vector<Compared> rows;
    std::array<Card,6> cards {{{Category::delay}, {Category::amplitude}, {Category::dynamics},
                              {Category::distortion}, {Category::stereo}, {Category::loudness}}};
};
inline bool valid (const Key& k)
{
    return k.recipe && k.frames && k.repeats && ! k.channel.empty()
        && std::isfinite (k.hz) && k.hz >= 0. && std::isfinite (k.level) && k.level <= 0.
        && (! k.measuredPreDbfs || std::isfinite (*k.measuredPreDbfs))
        && static_cast<unsigned> (k.category) < 6;
}
inline Result compare (const Run& a, const Run& b)
{
    Result out;
    if (! a.id || ! b.id || ! a.completed || ! b.completed
        || ! a.condition.rate || ! b.condition.rate || ! a.condition.buffer || ! b.condition.buffer
        || a.condition.host.empty() || b.condition.host.empty()
        || a.condition.wrapper.empty() || b.condition.wrapper.empty()) return out;
    if (a.id == b.id) { out.state = Result::State::sameRun; return out; }
    if (!(a.condition == b.condition)) { out.state = Result::State::differentCondition; return out; }
    using Map = std::map<Key, const Observation*>;
    auto index = [] (const Run& r)
    {
        Map rows;
        for (const auto& p : r.ordinary)
            if (valid (p.key))
            {
                const auto entry = rows.emplace (p.key, &p);
                if (! entry.second || ! p.ordinal || ! p.take) entry.first->second = nullptr;
            }
        return rows;
    };
    const auto left = index (a), right = index (b);
    for (const auto& [key, p] : left)
    {
        const auto q = right.find (key);
        auto& card = out.cards[static_cast<std::size_t> (key.category)];
        if ((key.recipe == 12 && ! key.measuredPreDbfs) || ! p || q == right.end() || ! q->second || ! p->value || ! q->second->value
            || ! std::isfinite (*p->value) || ! std::isfinite (*q->second->value)
            || ! std::isfinite (*q->second->value - *p->value))
        { ++card.unavailable; continue; }
        out.rows.push_back ({key, *p->value, *q->second->value, *q->second->value - *p->value});
        ++card.matched;
    }
    for (const auto& [key, _] : right)
        if (! left.count (key)) ++out.cards[static_cast<std::size_t> (key.category)].unavailable;
    out.state = Result::State::ready;
    return out;
}

// The wording is explicitly restricted to comparable level observations.
inline bool noLevelDifference (const Result& result)
{
    if (result.state != Result::State::ready) return false;
    bool any = false;
    for (const auto& row : result.rows)
        if (row.key.unit == Unit::dB)
        {
            if (!valid (row.key) || (row.key.recipe == 12 && !row.key.measuredPreDbfs)
                || !std::isfinite (row.a) || !std::isfinite (row.b)
                || row.delta != row.b - row.a || row.delta != 0.) return false;
            any = true;
        }
    return any;
}

inline std::vector<Compared> largestByUnit (const Result& compared, Unit unit, unsigned cap = 5)
{
    if (compared.state != Result::State::ready || cap == 0) return {};
    std::vector<Compared> rows;
    for (const auto& x : compared.rows)
        if (x.key.unit == unit && valid (x.key)
            && (x.key.recipe != 12 || x.key.measuredPreDbfs.has_value())
            && std::isfinite (x.a) && std::isfinite (x.b) && std::isfinite (x.delta)
            && x.delta == x.b - x.a)
            rows.push_back (x);
    std::sort (rows.begin(), rows.end(), [] (const Compared& a, const Compared& b) {
        return std::abs (a.delta) == std::abs (b.delta) ? a.key < b.key
                                                       : std::abs (a.delta) > std::abs (b.delta);
    });
    cap = std::min (cap, 5u);
    if (rows.size() > cap) rows.resize (cap);
    return rows;
}
}
