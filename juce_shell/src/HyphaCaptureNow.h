#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace hypha::capture_history
{
// Live-only readout. The retained measurement history, manual HOLD and audio do not change.
class LiveReadout
{
public:
    bool setIsolation (bool value) noexcept
    {
        if (value == isolated)
            return false;
        isolated = value;
        if (isolated)
            for (auto& input : inputs)
                input.awaitingFresh = true;
        return true;
    }

    void accept (bool delta, std::uint64_t epoch, std::uint64_t generation, std::uint64_t frames) noexcept
    {
        auto& input = inputs[delta];
        const auto advances = input.last.has_value()
            && (input.last->epoch != epoch || generation > input.last->generation
                || (generation == input.last->generation && frames > input.last->frames));
        if (! input.last.has_value() || advances)
            input.last = Stamp { epoch, generation, frames };
        if (! isolated && advances)
            input.awaitingFresh = false;
    }

    bool mask (bool delta) const noexcept { return isolated || inputs[delta].awaitingFresh; }

private:
    struct Stamp { std::uint64_t epoch, generation, frames; };
    struct Input { std::optional<Stamp> last; bool awaitingFresh = false; };
    std::array<Input, 2> inputs;
    bool isolated = false;
};
}
