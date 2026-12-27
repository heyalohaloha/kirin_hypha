#pragma once
#include "HyphaMetricFacePainter.h"
#include "HyphaMetricInstrumentCandidate.h"
#include <memory>
#include <utility>
namespace hypha::metric_face
{
struct Selection
{
    metric_needle::Face face = metric_needle::Face::vu;
    metric_needle::FrameUpdate frames;
    using ChassisProvider = std::shared_ptr<const MetricChassisPair> (*)();
    std::shared_ptr<const MetricChassisPair> candidateChassis;
    ChassisProvider chassisProvider = nullptr;

    // Message-thread render path only. A failed decode also consumes the provider;
    // ordinary VU painting retains the existing non-candidate fallback.
    const MetricChassisPair* candidateArtwork()
    {
        if (const auto get = std::exchange (chassisProvider, nullptr); ! candidateChassis && get)
            candidateChassis = get();
        return candidateChassis.get();
    }
    MeterBackdrop candidateBackdrop;
    // PRE local SHARP exceeds the optional CPU gate; production keeps it absent.
    // Test fixtures may enable it only to exercise shared geometry.
    bool preSharpAvailable = false;
    bool configured = false;

    std::optional<bool> referenceReady() const noexcept
    {
        if (! metric_needle::metric (face)) return std::nullopt;
        const auto& frame = frames.current();
        return frame.face == face && frame.status == metric_needle::Status::ready && std::isfinite (frame.median);
    }

    // The song the needles of a metric face are read against (a ready frame's own), else none.
    juce::String referenceSong() const
    {
        return referenceReady().value_or (false) ? juce::String::fromUTF8 (frames.current().song.c_str()) : juce::String();
    }
};
}
