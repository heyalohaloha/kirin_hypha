#pragma once
#include <cstdint>
#include <juce_core/juce_core.h>
namespace hypha::pair_repair
{
// One offered rebind: the ticket and both exact IDs must still hold when the user presses.
struct Offer
{
    juce::String oldId, newId, name;
    std::uint64_t ticket {};
    bool operator== (const Offer& other) const
    { return oldId == other.oldId && newId == other.newId && ticket == other.ticket; }
};
}
