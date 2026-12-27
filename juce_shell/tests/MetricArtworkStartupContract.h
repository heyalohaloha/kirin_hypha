#pragma once
#include <chrono>
#include <iostream>
#include <stdexcept>
#include "../src/HyphaObservatoryView.h"

namespace hypha::tests::metric_art_start
{
inline int providerCalls = 0; // only called on the fixture's message thread.
inline std::shared_ptr<const metric_face::MetricChassisPair> missingArtwork()
{
    ++providerCalls;
    return {}; // failure should be cached, not retried on every paint.
}
inline void verify()
{
    using Clock = std::chrono::steady_clock;
    for (const auto role : {observatory::Role::pre, observatory::Role::post})
    {
        const auto before = providerCalls;
        const auto start = Clock::now();
        const observatory::View initial (role, {}, &missingArtwork);
        const auto detachedViewUs = std::chrono::duration_cast<std::chrono::microseconds> (
            Clock::now() - start).count();
        if (providerCalls != before)
            throw std::runtime_error ("constructor must not decode optional candidate artwork");
        // This probe measures a UI component, not a full DAW scan or a first native editor paint.
        std::cout << "STARTUP_STATIC_FIXTURE role=" << (role == observatory::Role::pre ? "PRE" : "POST")
                  << " detached_view_ctor_us=" << detachedViewUs << '\n';
        metric_face::Selection candidate;
        candidate.chassisProvider = &missingArtwork;
        if (candidate.candidateArtwork() != nullptr || candidate.candidateArtwork() != nullptr
            || providerCalls != before + 1)
            throw std::runtime_error ("failed candidate artwork load must be attempted once");
    }
}
}
