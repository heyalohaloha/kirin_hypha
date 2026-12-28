#pragma once
#include "HyphaMissingPairRepair.h"
#include "live_compare/ReaperAutomaticPairTrack.h"
#include <atomic>
#include <juce_core/juce_core.h>

namespace hypha::automatic_pair
{
// Intent and discovery are non-audio state. The existing exact pair remains the only binding.
struct State
{
    mutable juce::CriticalSection lock;
    std::atomic<bool> inhibited { false };
    std::atomic<bool> disconnected { false };
    juce::String failedManualId; // Restrict retries to the PRE explicitly requested by the user.
    live_compare::AutomaticPairTrackHistory<juce::String> trackHistory;
};
}
