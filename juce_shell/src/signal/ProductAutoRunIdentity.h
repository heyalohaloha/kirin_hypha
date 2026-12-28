#pragma once
#include <array>
#include <cstdint>
namespace hypha::signal_product
{
// POST presentation only. A freshly accepted manual safety step owns a new
// native command, but Rust's Journey and file owner still use the stage-one ID.
constexpr std::uint64_t autoPresentationRun (bool available, std::uint8_t stage,
    std::uint64_t picked, std::uint64_t observed, std::uint64_t currentAction,
    std::uint64_t original, std::uint64_t previousPress, std::uint8_t previousStage,
    bool sameContext) noexcept
{
    if (! available || ! picked || picked != observed) return 0;
    if (stage == 1) return picked; // a restart is a new result namespace
    if (! sameContext || ! original || ! previousPress || ! previousStage) return 0;
    // The two quiet pilots have one owner. Only the offer for pilot 3 can
    // continue its presentation. The native pair checks both actual returns.
    if (previousStage != 1 || stage != 3 || currentAction != picked
        || picked <= previousPress) return 0;
    return original;
}
constexpr std::uint64_t autoRevokedPresentationRun (std::uint64_t revoked,
    std::uint64_t original, std::uint64_t lastOffer, std::uint64_t lastNativeAction,
    bool sameContext) noexcept
{
    // Only accepted identities may map back.
    return revoked && original && sameContext
        && (revoked == lastOffer || revoked == lastNativeAction) ? original : revoked;
}
// The first accepted press owns the original context. A user selecting an
// exact report point can preserve that already completed view on the same
// route, but may never expand the provenance of a newly arriving AUTO result.
using AutoResultContext = std::array<std::uint64_t, 3>; // pair ticket, format epoch, starting product revision
constexpr bool autoContextMatches (const AutoResultContext& started, const AutoResultContext& current,
                                   bool restoring, std::uint64_t retainedViewRevision = 0) noexcept
{
    return ! restoring && started[0] && started[1] && started[2]
        && started[0] == current[0] && started[1] == current[1]
        && current[2] == (retainedViewRevision ? retainedViewRevision : started[2]);
}
constexpr bool isCurrentAutoPoint (std::uint64_t originalRun, std::uint64_t pointSession) noexcept
{ return originalRun != 0 && originalRun == pointSession; }
}
