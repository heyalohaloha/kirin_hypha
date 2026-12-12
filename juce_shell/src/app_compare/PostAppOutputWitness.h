#pragma once
#include "PostHelperProcessorPort.h"
#include <atomic>

namespace hypha::app_compare
{
// One writer, the POST processing path. Only an exact completed callback may
// publish an affirmative pair. Retiring an action on the message thread
// changes the expected epoch/after boundary, never this callback-owned stamp.
class PostAppOutputWitness final
{
public:
    void publish(std::uint64_t epoch, std::uint64_t callback) noexcept
    {
        revision.fetch_add(1);
        observedEpoch.store(epoch);
        observedCallback.store(epoch != 0 ? callback : 0);
        revision.fetch_add(1);
    }

    PostAppHostFacts read(std::uint64_t host, bool live, std::uint64_t requested,
                          std::uint64_t requestedAfter) const noexcept
    {
        PostAppHostFacts result {host, 0, 0, live};
        const auto before = revision.load();
        if (before % 2 != 0 || ! live || requested == 0 || host <= requestedAfter)
            return result;
        const auto epoch = observedEpoch.load();
        const auto callback = observedCallback.load();
        if (before == revision.load() && epoch == requested && callback == host)
        {
            result.aEpoch = epoch;
            result.aCallback = callback;
        }
        return result;
    }

private:
    std::atomic<std::uint64_t> revision {0}, observedEpoch {0}, observedCallback {0};
};
}
