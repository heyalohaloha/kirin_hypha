#pragma once
#include <cstdint>

namespace hypha::app_compare
{
// Message thread, display only. The page may look while a callback is still running, or just after one block of the App
// came too late: at that instant the last proof of its sound is the block before. The page keeps saying what it said
// until the sound has been missing for holdNanos. Nothing here admits a frame, changes the output or answers an END.
class PostAppOutputHold final
{
public:
    static constexpr std::uint64_t holdNanos = 400'000'000;
    struct Facts
    {
        bool chosen = false, live = false;   // the App's side is wanted, and the DAW is calling
        bool heard = false, signal = false;  // the newest finished callback played this App; its sound is not silent
        std::uint64_t generation = 0, format = 0;
    };
    struct View { bool heard = false, signal = false; };

    View observe (const Facts& now, std::uint64_t nanos) noexcept
    {
        if (! now.chosen || ! now.live || now.generation == 0 || now.generation != generation || now.format != format)
        {
            *this = {};
            generation = now.generation;
            format = now.format;
        }
        if (! now.chosen || ! now.live || now.generation == 0) return {};
        if (now.heard)
        {
            confirmed = true;
            confirmedAt = nanos;
            signal = now.signal;
        }
        else if (confirmed && (nanos < confirmedAt || nanos - confirmedAt >= holdNanos)) confirmed = false;
        return { confirmed, confirmed && signal };
    }
private:
    std::uint64_t generation = 0, format = 0, confirmedAt = 0;
    bool confirmed = false, signal = false;
};
}
