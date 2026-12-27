#pragma once

#include <cstdint>

namespace hypha::app_compare
{
// Pure control-side accumulator for a future processor RT witness. The
// positive tag is emitted only after the verified POST output path leaves the
// role-local A unchanged. "E off" or "child gone" are not that tag.
class PostHelperAReturnWitness final
{
public:
    enum class Output { unknown, ordinaryUnityPostA, otherOutput };
    struct Stamp
    {
        std::uint64_t epoch = 0, callback = 0;
        Output output = Output::unknown;
    };

    constexpr bool begin(std::uint64_t epoch, std::uint64_t currentCallback) noexcept
    {
        if (epoch == 0 || epoch <= generation || currentCallback == 0)
            return false;
        generation = epoch;
        latest = currentCallback;
        confirmed = false;
        return true;
    }

    constexpr bool observe(Stamp stamp) noexcept
    {
        if (generation == 0 || stamp.epoch != generation || stamp.callback <= latest)
            return false;
        latest = stamp.callback;
        confirmed = stamp.output == Output::ordinaryUnityPostA;
        return confirmed;
    }

    constexpr bool corroborates(std::uint64_t epoch, std::uint64_t currentCallback,
                                bool liveHostCallback) const noexcept
    {
        return liveHostCallback && confirmed && epoch == generation && currentCallback == latest;
    }

private:
    std::uint64_t generation = 0, latest = 0;
    bool confirmed = false;
};
}
