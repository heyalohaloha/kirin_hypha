#pragma once

#include <array>
#include <cstddef>

namespace hypha::level_metrics
{
enum class Metric
{
    momentary,
    shortTerm,
    integrated,
    crest,
    psr,
    truePeak,
    maximumTruePeak,
    loudnessRange,
    plr,
};

struct Layout
{
    std::array<Metric, 3> main;
    std::array<Metric, 5> support;
};

constexpr Layout layoutFor (bool trackStem) noexcept
{
    return trackStem
        ? Layout {
            { Metric::momentary, Metric::shortTerm, Metric::crest },
            { Metric::psr, Metric::truePeak, Metric::maximumTruePeak,
              Metric::integrated, Metric::loudnessRange }
          }
        : Layout {
            { Metric::momentary, Metric::shortTerm, Metric::integrated },
            { Metric::psr, Metric::truePeak, Metric::maximumTruePeak,
              Metric::plr, Metric::loudnessRange }
          };
}

constexpr const char* label (Metric metric) noexcept
{
    switch (metric)
    {
        case Metric::momentary:       return "M";
        case Metric::shortTerm:       return "S";
        case Metric::integrated:      return "I";
        case Metric::crest:           return "CREST";
        case Metric::psr:             return "PSR";
        case Metric::truePeak:        return "TP";
        case Metric::maximumTruePeak: return "MAX TP";
        case Metric::loudnessRange:   return "LRA";
        case Metric::plr:             return "PLR";
    }
    return "";
}

// What the value is and what it is used for (2026-10-04).
// Facts and uses only, no judgement of the value (R-22). Shown after "POST. ", "PRE. " or "POST minus PRE. ".
constexpr const char* scopeHelp (Metric metric) noexcept
{
    switch (metric)
    {
        case Metric::momentary:
            return "Momentary loudness (M): the loudness over 400 ms, moment by moment. Read it while playing to compare passages.";
        case Metric::shortTerm:
            return "Short-term loudness (S): the loudness over 3 seconds, phrase by phrase. Compare sections such as verse and chorus.";
        case Metric::integrated:
            return "I counts playback in the order heard, including each loop. For the whole song, choose Reset Meter Session and play once from start to end.";
        case Metric::maximumTruePeak:
            return u8"Highest true peak (MAX TP) since Meter Session reset, including inter-sample peaks. A value with ≥ is a lower bound.";
        case Metric::loudnessRange:
            return "Loudness range (LRA) since Meter Session reset. It needs 60 s of playback; until then the time left shows. A dash is not zero.";
        case Metric::plr:
            return "Average song dynamics (PLR): highest true peak minus integrated loudness. Compare PRE and POST to see how much limiting reduced it.";
        case Metric::truePeak:
            return "True peak (TP) in the current window, inter-sample peaks included. Watch it against a ceiling such as -1 dBTP.";
        case Metric::crest:
            return "Crest factor (CREST): peak minus RMS, the dynamics of the moment. Compare PRE and POST to see how much transients were reduced.";
        case Metric::psr:
            return "PSR is the highest True Peak minus LUFS-S, both over the same 3 seconds. Compare PRE and POST to see how much dynamics were reduced.";
    }
    return "";
}

constexpr bool hasUniqueMetrics (Layout layout) noexcept
{
    for (std::size_t index = 0; index < layout.main.size(); ++index)
    {
        for (std::size_t other = index + 1; other < layout.main.size(); ++other)
            if (layout.main[index] == layout.main[other]) return false;
        for (const auto support : layout.support)
            if (layout.main[index] == support) return false;
    }
    for (std::size_t index = 0; index < layout.support.size(); ++index)
        for (std::size_t other = index + 1; other < layout.support.size(); ++other)
            if (layout.support[index] == layout.support[other]) return false;
    return true;
}

static_assert (hasUniqueMetrics (layoutFor (true)));
static_assert (hasUniqueMetrics (layoutFor (false)));
}
