#include "PostHelperMacProductPortFactory.h"
#include "../HyphaThreadName.h"
#include "PostHelperMacProductOwner.h"
#include "PostHelperFirstCommandWait.h"
#include "PostHelperQuiesceShutdown.h"
#include "PostHelperProductFacts.h"
#include <atomic>
#include <chrono>
#include <thread>

#if defined(__APPLE__) && defined(HYPHA_POST_APP_PRODUCT_SERVICE_TARGET)
#include <pthread.h>
namespace hypha::app_compare
{
namespace
{
class PostHelperMacService final : public PostHelperProcessorPort
{
public:
    explicit PostHelperMacService(RefOutput& output)
        : route(output), worker([this] { ::hypha::nameThisThread ("hypha-app-help"); service(); }) {}

    ~PostHelperMacService() override
    {
        quiescePostHelperBeforeJoin(
            [this] { stop.store(true, std::memory_order_release); },
            [this] { route.select(false); },
            [this] { firstCommand.close(); },
            [this] { worker.join(); });
        // Longer than the two seconds after which a hung helper is killed, so it is collected here.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds (3);
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (owner.shutdownOneTurn(route.readerFenced()))
                return;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    bool authenticatedProduct() const noexcept override { return mailbox.authenticatedProduct(); }
    PostAppRequestResult request(PostAppAction action) noexcept override
    {
        const auto result = mailbox.request(action);
        if (result == PostAppRequestResult::accepted)
            firstCommand.accepted();
        return result;
    }
    PostAppSnapshot snapshot() const noexcept override { return mailbox.snapshot(); }

    void observeHost(PostAppHostFacts facts) noexcept override
    {
        // One message-thread writer. The worker never treats a mixed
        // callback/epoch tuple as evidence for audible ordinary A.
        hostSequence.fetch_add(1);
        hostCallback.store(facts.hostCallback);
        returnEpoch.store(facts.aEpoch);
        returnCallback.store(facts.aCallback);
        idleDismissal.store(facts.idleDismissal);
        hostRate.store(facts.hostRateHz);
        hostFormat.store(facts.hostFormatGeneration);
        const bool liveChanged = hostLive.exchange(facts.hostLive) != facts.hostLive;
        hostSequence.fetch_add(1);
        if (liveChanged) firstCommand.hostStateChanged();
    }

private:
    void service() noexcept
    {
        // This thread carries sound the user is listening to. It is not the
        // DAW's audio thread; it must only not queue behind ordinary work.
        owner.qosResult = ::pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
        if (! verifyPostHelperLaunchAvailability(mailbox, 1, HYPHA_POST_APP_PRODUCT_VERSION))
            return;
        using Admission = PostHelperMacProductOwner::Admission;
        using Phase = PostAppSnapshot::Phase;
        using Output = PostHelperAReturnWitness::Output;
        bool awaitCommand = owner.canWaitForCommand();
        while (! stop.load(std::memory_order_acquire))
        {
            if (awaitCommand && ! firstCommand.wait())
                return;
            if (stop.load(std::memory_order_acquire))
                return;
            awaitCommand = false; // A torn host fact does not consume the queued request.
            PostAppHostFacts observed {};
            const auto before = hostSequence.load();
            if (before % 2 == 0)
            {
                const PostAppHostFacts candidate {hostCallback.load(), returnEpoch.load(),
                                                  returnCallback.load(), hostLive.load(), hostRate.load(),
                                                  hostFormat.load(), idleDismissal.load()};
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
            evidence.expectedSampled = admitted;
            // Local expectation only. Machine format is not OS consent or
            // the actual helper's offer; those arrive from the native tap.
            evidence.expected.rateHz = format.rateHz;
            evidence.expected.clockDomain = format.clockDomain;
            evidence.expected.identity.formatGeneration = format.formatGeneration;
            evidence.expected.layout = kirin::app_compare::wire::Layout::stereoLR;
            evidence.maximumFrameAgeNs = 200000000;
            const bool readerFenced = route.readerFenced();
            evidence.receiverQuiescent = readerFenced;
            evidence.callbackFenced = readerFenced;
            evidence.hostLive = observed.hostLive;
            evidence.idleDismissal = observed.idleDismissal;
            evidence.hostCallback = observed.hostCallback;
            evidence.hostRateHz = observed.hostRateHz;
            evidence.hostFormatGeneration = observed.hostFormatGeneration;
            evidence.ordinaryA = {observed.aEpoch, observed.aCallback,
                                  observed.aEpoch != 0 ? Output::ordinaryUnityPostA : Output::unknown};
            owner.serviceOneTurn(evidence);
            awaitCommand = owner.canWaitForCommand();
            if (! awaitCommand)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    RefOutput& route;
    PostHelperControlMailbox mailbox;
    PostHelperMacProductOwner owner {mailbox, route, 1, HYPHA_POST_APP_PRODUCT_VERSION};
    std::atomic<std::uint64_t> hostSequence {0}, hostCallback {0}, returnEpoch {0}, returnCallback {0}, idleDismissal {0};
    std::atomic<bool> hostLive {false};
    std::atomic<std::uint32_t> hostRate {0};
    std::atomic<std::uint64_t> hostFormat {0};
    std::atomic<bool> stop {false};
    PostHelperFirstCommandWait firstCommand;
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
