#pragma once

#include <limits>

namespace hypha::reference_ui
{
enum class Readiness
{
    disconnected,
    waiting,
    verifying,
    ready,
    rejected,
};

enum class BlindPhase
{
    unavailable,
    available,
    starting,
    active,
    revealed,
    invalidated,
};

inline bool isBlindSession (BlindPhase phase) noexcept
{
    return phase == BlindPhase::starting || phase == BlindPhase::active
        || phase == BlindPhase::revealed || phase == BlindPhase::invalidated;
}

inline bool isBlindAudition (BlindPhase phase) noexcept
{
    return phase == BlindPhase::active || phase == BlindPhase::revealed;
}

inline double unavailableValue() noexcept
{
    return std::numeric_limits<double>::quiet_NaN();
}

// A／B／C／V の役の文字。slot 1 = V（Version）、2 = C（Check）、3 = B（REF、B セットの曲）。
inline const char* roleLetter (int slot) noexcept
{
    return slot == 1 ? "V" : slot == 2 ? "C" : slot == 3 ? "B" : "A";
}
}
