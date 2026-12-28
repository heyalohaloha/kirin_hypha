#pragma once
#include "ReferenceRuntimeV2Source.h"
#include "ReferenceReadPermission.h"
#include <atomic>
#include <cstdint>

// macOS may refuse a song and allow it again at any moment. What decides is the state a role meets when it looks, not
// a history of it (INV-S58): the role that finds its song refused ends there and then whatever sounds, is held or
// waits for it, and only a press made after that plays it. A refusal that was lifted before anybody of the role had
// looked was a pause like every other interrupted read: nobody was told of it, and nothing has to be made up for.
namespace hypha::reference_audition::revision_detail
{
struct Authority
{
    std::atomic<std::uint64_t> invalidation { 0 }, unavailable { 0 }, verifiedGeneration { 0 };
    std::atomic<std::uint64_t> refusals { 0 };  // how often macOS said no; the answer on the screen names one of them
    std::atomic<bool> lookRefused { false };    // what the last finished look was told, confirmed or not: nothing begins

    bool refusedNow() const noexcept // confirmed: whatever sounds or is held ends
    { return unavailable.load (std::memory_order_acquire) == sourceReadBlockedValue; }

    bool mayNotBegin() const noexcept { return refusedNow() || lookRefused.load (std::memory_order_acquire); }

    // One look with one answer: a refusal that is confirmed while it is read is an answer, never a pause.
    enum class Begin { may, wait, refused };
    Begin begin() const noexcept
    { return refusedNow() ? Begin::refused : ! lookRefused.load (std::memory_order_acquire) ? Begin::may : refusedNow() ? Begin::refused : Begin::wait; }

    void confirmUnavailable (const juce::String& failure) noexcept
    {
        const auto told = sourceFailureValue (failure);
        if (unavailable.exchange (told, std::memory_order_acq_rel) != told && told == sourceReadBlockedValue)
            refusals.fetch_add (1, std::memory_order_acq_rel);
    }
};
}
