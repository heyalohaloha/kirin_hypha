#include "PostHelperMacProductPortFactory.h"
#include "PostHelperMacProductOwner.h"
#include "PostHelperProductFacts.h"
#include <atomic>
#include <chrono>
#include <thread>

#if defined(__APPLE__) && defined(HYPHA_POST_APP_PRODUCT_SERVICE_TARGET)
namespace hypha::app_compare
{
namespace
{
class PostHelperMacService final : public PostHelperProcessorPort
{
public:
    explicit PostHelperMacService(RefOutput& output)
        : route(output), worker([this] { service(); }) {}

    ~PostHelperMacService() override
    {
        stop.store(true, std::memory_order_release);
        worker.join();
        for (unsigned attempt = 0; attempt < 2000; ++attempt)
        {
            if (owner.shutdownOneTurn(true))
                return;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    bool authenticatedProduct() const noexcept override { return mailbox.authenticatedProduct(); }
    PostAppRequestResult request(PostAppAction action) noexcept override { return mailbox.request(action); }
    PostAppSnapshot snapshot() const noexcept override { return mailbox.snapshot(); }

    void observeHost(PostAppHostFacts facts) noexcept override
    {
        // One message-thread writer. The worker never treats a mixed
        // callback/epoch tuple as evidence for audible ordinary A.
        hostSequence.fetch_add(1);
        hostCallback.store(facts.hostCallback);
        returnEpoch.store(facts.aEpoch);
        returnCallback.store(facts.aCallback);
        hostLive.store(facts.hostLive);
        hostSequence.fetch_add(1);
    }

private:
    void service() noexcept
    {
        if (! verifyPostHelperLaunchAvailability(mailbox, 1, HYPHA_POST_APP_PRODUCT_VERSION))
            return;
        using Admission = PostHelperMacProductOwner::Admission;
        using Phase = PostAppSnapshot::Phase;
        using Output = PostHelperAReturnWitness::Output;
        std::uint64_t lastArmedCb = 0;
        while (! stop.load(std::memory_order_acquire))
        {
            PostAppHostFacts observed {};
            const auto before = hostSequence.load();
            if (before % 2 == 0)
            {
                const PostAppHostFacts candidate {hostCallback.load(), returnEpoch.load(),
                                                  returnCallback.load(), hostLive.load()};
                if (hostSequence.load() == before)
                    observed = candidate;
            }
            if (hostSequence.load() != before || before % 2 != 0)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                continue;
            }
            const auto state = mailbox.snapshot();
            const bool admitted = state.phase == Phase::matching || state.phase == Phase::listening;
            const auto format = admitted ? currentNativeFormat() : NativeFormatFacts {};
            PostHelperMacProductOwner::Evidence evidence {};
            // Matching is only reached after the authenticated helper's explicit
            // picker confirmation. Core Audio must still allow the actual tap.
            evidence.permission = admitted && format.rateHz != 0 ? Admission::userPermitted : Admission::unknown;
            evidence.offered.rateHz = format.rateHz;
            evidence.offered.clockDomain = format.clockDomain;
            evidence.offered.identity.formatGeneration = format.formatGeneration;
            evidence.offered.layout = kirin::app_compare::wire::Layout::stereoLR;
            evidence.expected = evidence.offered;
            evidence.maximumFrameAgeNs = 200000000;
            const bool armed = route.armed();
            if (armed)
                lastArmedCb = observed.hostCallback;
            evidence.receiverQuiescent = ! armed;
            evidence.callbackFenced = ! armed && (! observed.hostLive || observed.hostCallback != lastArmedCb);
            evidence.hostLive = observed.hostLive;
            evidence.hostCallback = observed.hostCallback;
            evidence.ordinaryA = {observed.aEpoch, observed.aCallback,
                                  observed.aEpoch != 0 ? Output::ordinaryUnityPostA : Output::unknown};
            owner.serviceOneTurn(evidence);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    RefOutput& route;
    PostHelperControlMailbox mailbox;
    PostHelperMacProductOwner owner {mailbox, route, 1, HYPHA_POST_APP_PRODUCT_VERSION};
    std::atomic<std::uint64_t> hostSequence {0}, hostCallback {0}, returnEpoch {0}, returnCallback {0};
    std::atomic<bool> hostLive {false};
    std::atomic<bool> stop {false};
    std::thread worker;
};
}

std::unique_ptr<PostHelperProcessorPort> makeVerifiedMacPostAppProductPort(RefOutput& route) noexcept
{
    try { return std::make_unique<PostHelperMacService>(route); }
    catch (...) { return {}; }
}
}
#endif
