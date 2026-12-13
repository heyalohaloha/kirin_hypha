#pragma once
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
    juce::String differentTrackId; // REAPER identified this PRE on another track; an unknown scan keeps it manual.
};
}
