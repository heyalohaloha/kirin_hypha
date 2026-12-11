#pragma once
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

// Project the POST integrated reference into a publish, retire, or no-op decision.
namespace hypha::reference_lu_projection
{
constexpr auto missing = std::numeric_limits<double>::quiet_NaN();
constexpr std::uint64_t maxExactRevision = 9'007'199'254'740'991ULL;

enum class Window : std::uint8_t { momentary = 0, shortTerm = 1, integrated = 2 };
enum class Zero : std::uint8_t { noSong = 0, noValue = 1, ready = 2 };
enum class Action { none, retire, publish };

struct Gate
{
    bool connected = false;
    bool currentPostInSameChain = false;
    bool twoMix = false;
    bool confirmsNotBlind = false;
    bool confirmsNotOffline = false;
    // Product wrapper proves the exact live handle + lease for its own last
    // publication under existing serialization, not just a matching name.
    bool canRetireOwnPrior = false;
};

struct Observation
{
    bool freshForCurrentEpoch = false;
    Window window = Window::integrated;
    Zero zero = Zero::noSong;
    std::uint64_t revision = 0;
    // Only already authoritative values in the Watch receiver's agreed units.
    // The second optional is the delta for this exact reference and same window.
    std::optional<double> zeroLufs;
    std::optional<double> deltaLu;
};

struct Output
{
    Action action;
    Window window = Window::integrated;
    Zero zero = Zero::noSong;
    std::uint64_t revision = 0;
    double zeroLufs = missing;
    double deltaLu = missing;
};

inline Output project (const Gate& gate, const Observation& observation) noexcept
{
    const Output absent { gate.canRetireOwnPrior ? Action::retire : Action::none };
    if (! gate.connected || ! gate.currentPostInSameChain || ! gate.twoMix
        || ! gate.confirmsNotBlind || ! gate.confirmsNotOffline
        || ! observation.freshForCurrentEpoch || observation.revision == 0
        || observation.revision > maxExactRevision
        || observation.window != Window::integrated) // M/S are not published by this route.
        return absent;

    switch (observation.zero)
    {
        case Zero::noSong:
        case Zero::noValue:
            return { Action::publish, observation.window, observation.zero, observation.revision };
        case Zero::ready:
            if (! observation.zeroLufs || ! std::isfinite (*observation.zeroLufs))
                return { Action::publish, observation.window, Zero::noValue, observation.revision };
            return { Action::publish, observation.window, Zero::ready, observation.revision,
                     *observation.zeroLufs,
                     observation.deltaLu && std::isfinite (*observation.deltaLu)
                         ? *observation.deltaLu : missing };
    }
    return absent;
}
}
