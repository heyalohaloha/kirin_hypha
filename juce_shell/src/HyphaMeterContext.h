#pragma once

#include <cstdint>

namespace hypha::meter_context
{
enum class MeterContext : std::uint8_t
{
    trackStem = 0,
    twoMix = 1,
};

enum class ScaleMode : std::uint8_t
{
    wide = 0,
    focus = 1,
};

constexpr MeterContext defaultContext = MeterContext::twoMix;
constexpr ScaleMode defaultScale = ScaleMode::focus;

constexpr bool drumAttackAvailable (MeterContext context) noexcept
{
    return context == MeterContext::trackStem;
}

constexpr std::uint8_t stateValue (MeterContext value) noexcept
{
    return static_cast<std::uint8_t> (value);
}

constexpr std::uint8_t stateValue (ScaleMode value) noexcept
{
    return static_cast<std::uint8_t> (value);
}

// Watch codes are independent of the existing project state encoding.
constexpr std::uint8_t watchContextCode (MeterContext value) noexcept
{
    switch (value)
    {
        case MeterContext::trackStem: return 1;
        case MeterContext::twoMix: return 2;
    }
    return 0;
}

constexpr MeterContext contextFromState (int value) noexcept
{
    return value == stateValue (MeterContext::trackStem)
        ? MeterContext::trackStem : MeterContext::twoMix;
}

constexpr ScaleMode scaleFromState (int value) noexcept
{
    return value == stateValue (ScaleMode::wide) ? ScaleMode::wide : ScaleMode::focus;
}

constexpr ScaleMode initialScaleFor (MeterContext value) noexcept
{
    return value == MeterContext::trackStem ? ScaleMode::wide : ScaleMode::focus;
}

constexpr ScaleMode nextScale (ScaleMode value) noexcept
{
    return value == ScaleMode::wide ? ScaleMode::focus : ScaleMode::wide;
}

constexpr double loudnessFloor (ScaleMode value) noexcept
{
    return value == ScaleMode::wide ? -60.0 : -36.0;
}

static_assert (contextFromState (256) == defaultContext && contextFromState (-256) == defaultContext);
static_assert (scaleFromState (256) == defaultScale && scaleFromState (-256) == defaultScale);
static_assert (contextFromState (99u) == defaultContext);
static_assert (scaleFromState (99u) == defaultScale);
static_assert (initialScaleFor (MeterContext::trackStem) == ScaleMode::wide);
static_assert (initialScaleFor (MeterContext::twoMix) == ScaleMode::focus);
}
