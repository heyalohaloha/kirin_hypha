#include "PreDisplayController.h"
#include "../HyphaThreadName.h"

#include "PreDisplayPresence.h"
#include "PreDisplayProjection.h"
#include "PreDisplayProtocol.h"
#include "PreDisplayRepository.h"
#include "PreDisplaySharedRead.h"

namespace hypha::pre_display
{
    namespace
    {
        constexpr int guideScanEveryPolls = 5;
        constexpr int quietPollMs = 800;
        // 同じ答えを分け合う長さ。画面が読んでいる間は 30 ms、読み手がいない間は 400 ms。
        constexpr std::uint32_t readShareMs = 30, quietShareMs = 400;
        constexpr std::uint32_t readHoldMs = 1500;
    }

    struct Controller::WorkerState
    {
        explicit WorkerState (juce::File transportRoot)
            : repository (std::move (transportRoot)) {}

        GuideModel guide;
        ClockReaderState clock;
        GuideRepository repository;
        int pollsUntilGuideScan = 0;
        LeaseSchedule leases;
    };

    Controller::Controller (const ClockTap& clockTapIn, juce::File transportRootIn)
        : juce::Thread ("Kirin PRE display"),
          clockTap (clockTapIn),
          root (std::move (transportRootIn)),
          workerState (std::make_unique<WorkerState> (root))
    {
    }

    Controller::~Controller()
    {
        signalThreadShouldExit();
        notify();
        if (! stopThread (-1))
            jassertfalse;
        removeOwnLeaseFiles();
    }

    void Controller::configureAndStart (RuntimeIdentity identityIn)
    {
        if (root.getFullPathName().isEmpty())
            return;

        juce::File previousPresenceFile;
        juce::File previousAcknowledgementFile;
        juce::File previousCapabilityFile;
        juce::File currentPresenceFile;
        juce::File currentAcknowledgementFile;
        juce::File currentCapabilityFile;
        {
            const juce::ScopedLock lock (identityLock);
            const auto lease = prepareRuntimeLease (root, std::move (identityIn), identity, configured);
            if (! lease.valid())
                return;
            if (lease.identity.role != identity.role
                || lease.identity.workId != identity.workId
                || lease.identity.bindingId != identity.bindingId
                || lease.identity.runtimeInstanceId != identity.runtimeInstanceId)
                acceptedWorkReference = {};
            previousPresenceFile = ownPresenceFile;
            previousAcknowledgementFile = ownAcknowledgementFile;
            previousCapabilityFile = ownCapabilityFile;
            identity = lease.identity;
            configured = true;
            ownPresenceFile = lease.presenceFile;
            ownAcknowledgementFile = lease.acknowledgementFile;
            ownCapabilityFile = lease.capabilityFile;
            currentPresenceFile = ownPresenceFile;
            currentAcknowledgementFile = ownAcknowledgementFile;
            currentCapabilityFile = ownCapabilityFile;
        }
        if (previousPresenceFile != currentPresenceFile)
            removePresence (previousPresenceFile);
        if (previousAcknowledgementFile != currentAcknowledgementFile)
            removeAcknowledgement (previousAcknowledgementFile);
        if (previousCapabilityFile != currentCapabilityFile)
            removeCapability (previousCapabilityFile);
        if (! isThreadRunning())
            startThread (juce::Thread::Priority::low);
        notify();
    }

    bool Controller::beingRead() const noexcept
    {
        return everRead.load (std::memory_order_acquire)
            && juce::Time::getMillisecondCounter() - lastReadMs.load (std::memory_order_acquire) < readHoldMs;
    }

    void Controller::noteRead() const noexcept
    {
        const bool was = beingRead();
        lastReadMs.store (juce::Time::getMillisecondCounter(), std::memory_order_release);
        everRead.store (true, std::memory_order_release);
        if (! was) const_cast<Controller*> (this)->notify();  // 読み始めはすぐ映し直す
    }

    void Controller::run()
    { ::hypha::nameThisThread ("hypha-predisp");
        while (! threadShouldExit())
        {
            RuntimeIdentity currentIdentity;
            {
                const juce::ScopedLock lock (identityLock);
                if (configured)
                    currentIdentity = identity;
            }

            if (safeId (currentIdentity.instanceId))
            {
                const auto now = juce::Time::currentTimeMillis();
                workerState->clock.refresh (clockTap, now);
                GuideReceipt receipt;
                bool scannedGuide = false;
                const bool read = beingRead();
                if (! read || workerState->pollsUntilGuideScan <= 0)
                {
                    sharedReadWindowMs = read ? readShareMs : quietShareMs;
                    const auto pending = workerState->repository.pendingConnection (now, currentIdentity);
                    bool asked = false; // 新しい接続の依頼には、画面を閉じていても次の期限を待たずに居る事を知らせる
                    {
                        const juce::ScopedLock lock (connectionLock);
                        asked = pending.validAt (now) && pending.observedAtMs != connectionRequest.observedAtMs;
                        connectionRequest = pending;
                    }
                    workerState->leases.service (now, read, currentIdentity, [&] (bool unread)
                    {
                        const auto lease = unread ? unreadLeaseMs : readLeaseMs;
                        const bool capability = writeCapability (root, currentIdentity, now, lease);
                        return writePresence (root, currentIdentity, workerState->clock.snapshot(),
                                              workerState->clock.observedAtMs(), now, lease) && capability;
                    }, asked);
                    receipt = workerState->repository.refresh (workerState->guide, currentIdentity);
                    scannedGuide = true;
                    workerState->pollsUntilGuideScan = guideScanEveryPolls;
                }
                --workerState->pollsUntilGuideScan;
                const auto nextDisplay = projectDisplay (workerState->guide,
                                                         workerState->clock.snapshot(),
                                                         workerState->clock.observedAtMs(), now);
                const auto nextGuidePresentation = projectGuidePresentation (
                    workerState->guide, workerState->clock.snapshot(),
                    workerState->clock.observedAtMs(), now);
                publishDisplay (nextDisplay, nextGuidePresentation);
                if (scannedGuide)
                {
                    if (receipt.state == GuideRefreshState::accepted
                        && workerState->guide.valid())
                        writeAcknowledgement (root, currentIdentity,
                                              workerState->guide, nextDisplay, now);
                    else if (receipt.state == GuideRefreshState::rejected)
                        writeRejectedAcknowledgement (root, currentIdentity, receipt, now);
                    else if (receipt.state == GuideRefreshState::cleared)
                        removeAcknowledgement (root.getChildFile ("ack")
                            .getChildFile (currentIdentity.runtimeInstanceId + ".json"));
                }
            }
            wait (beingRead() ? static_cast<int> (projectionPollMs) : quietPollMs);
        }
    }

    void Controller::publishDisplay (DisplaySnapshot next, GuidePresentationSnapshot nextGuidePresentation)
    {
        const juce::ScopedLock lock (displayLock);
        display = std::move (next);
        guidePresentation = std::move (nextGuidePresentation);
    }

    void Controller::removeOwnLeaseFiles()
    {
        juce::File presenceFile;
        juce::File acknowledgementFile;
        juce::File capabilityFile;
        {
            const juce::ScopedLock lock (identityLock);
            presenceFile = ownPresenceFile;
            acknowledgementFile = ownAcknowledgementFile;
            capabilityFile = ownCapabilityFile;
        }
        removePresence (presenceFile);
        removeAcknowledgement (acknowledgementFile);
        removeCapability (capabilityFile);
    }
}
