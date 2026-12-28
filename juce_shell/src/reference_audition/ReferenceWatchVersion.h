#pragma once

#include "kirin_hypha_watch_reference_series_ffi.h"
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace hypha::reference_audition
{
struct VisualTimeline;
struct VisualViewChoice;
struct ReferenceWatchVersion
{
    enum Group : std::uint8_t { state, tone, whole, wholeDetail, dynamics, stereo };
    enum Alignment : std::uint8_t { aligned = 1, notAligned, aligning };

    static std::shared_ptr<const ReferenceWatchVersion> capture (const VisualTimeline*, const VisualViewChoice&,
        Group, Alignment, int channels, double now);
    bool submit (KirinHypha*, std::uint64_t reference, std::uint64_t snapshot) const noexcept;

    KirinWatchReferenceVersionV1 fields {};
    std::array<std::vector<float>, 4> a, v;
    std::array<std::array<double, 3>, 4> aRange {}, vRange {};
    std::vector<double> centers;
    std::vector<std::uint8_t> pass;
    unsigned metrics = 0;
    double observedAtMs = 0;
};
}
