#pragma once
#include <cstdint>
namespace hypha::measure_face::auto_comparison
{
// Immutable presentation identity, not a file open, saving or run-start token.
struct Intent
{
    std::uint64_t run {}, revision {}, presentation {};
    explicit operator bool() const noexcept { return run && revision && presentation; }
};
constexpr bool sameIntent (Intent offered, Intent current) noexcept
{
    return offered.run && offered.revision && offered.presentation
        && offered.run == current.run && offered.revision == current.revision
        && offered.presentation == current.presentation;
}
constexpr bool acceptReadOnlyIntent (Intent offered, Intent now, bool sameViewMode, bool samePair,
                                     std::uint64_t currentPresentation) noexcept
{
    return sameViewMode && samePair && sameIntent (offered, now) && now.presentation == currentPresentation;
}
}
