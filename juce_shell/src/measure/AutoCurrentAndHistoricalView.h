#pragma once
#include <cstdint>

namespace hypha::measure_face::auto_display
{
enum class Stage { normalBody, preparing, terminal, unavailable };

constexpr bool mayShowCurrentItem (Stage stage, bool ordinaryHeading, bool currentProof,
                                   bool hasPriorityReason) noexcept
{
    return stage == Stage::normalBody && ordinaryHeading && currentProof && ! hasPriorityReason;
}

constexpr bool hasCurrentResult (std::uint64_t run, std::uint64_t observedRun,
                                 std::uint64_t presentation, int observed) noexcept
{
    return run && (presentation || (observed > 0 && observedRun == run));
}
enum class HistoricalSurface { dropNotice, keepPending, render };
constexpr HistoricalSurface historicalSurface (bool sameScope, bool slotFree) noexcept
{ return ! sameScope ? HistoricalSurface::dropNotice : slotFree ? HistoricalSurface::render : HistoricalSurface::keepPending; }
constexpr bool historicalSlot (bool sameOrdinaryView, bool liveOrPreparing,
                               bool currentResult, bool manualSaveOwnsView) noexcept
{
    return sameOrdinaryView && ! liveOrPreparing && ! currentResult && ! manualSaveOwnsView;
}

// Only an explicit ordinary choice may show a previously copied result beside a current run.
constexpr bool mayPresentHistoricalCopy (bool sameOrdinaryView, bool manualSaveOwnsView,
                                         bool explicitChoice, bool currentOwnsView) noexcept
{
    return sameOrdinaryView && ! manualSaveOwnsView && (explicitChoice || ! currentOwnsView);
}
constexpr bool sameHistoricalCopyOffer (std::uint64_t menuChoice, std::uint64_t currentChoice) noexcept
{ return menuChoice != 0 && menuChoice == currentChoice; }
}
