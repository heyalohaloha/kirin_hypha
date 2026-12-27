#pragma once

#include "HyphaPairLabels.h"
#include "live_compare/ReaperCandidateNames.h"

namespace hypha::pair_labels
{
// An empty FX alias tells us nothing about the track. Preserve the PRE's published
// name by instance, leaving the host reader to reject duplicate IDs and order slots.
template <class Candidates>
void describeLocations (Candidates& candidates, std::vector<live_compare::ReaperCandidateName> locations)
{
    if (locations.empty()) return;
    std::map<juce::String, juce::String, ExactLess> tracks;
    for (const auto& candidate : candidates)
        if (candidate.hostName.isNotEmpty())
            tracks.emplace (candidate.instanceId, candidate.hostName);
    for (auto& location : locations)
        if (location.name.trim().isEmpty())
            if (const auto track = tracks.find (location.instance); track != tracks.end())
                location.name = track->second;
    live_compare::describeCandidateNames (candidates, locations);
}
}
