#pragma once

#include <atomic>
#include <memory>

#include <juce_core/juce_core.h>

#include "PreDisplayClock.h"
#include "PreDisplayModel.h"

namespace hypha::pre_display
{
    class Controller final : private juce::Thread
    {
    public:
        explicit Controller (const ClockTap& clockTapIn,
                             juce::File transportRootIn = transportRoot());
        ~Controller() override;

        void configureAndStart (RuntimeIdentity identityIn);
        void setName (const juce::String& name);
        DisplaySnapshot displaySnapshot() const;
        GuidePresentationSnapshot guidePresentationSnapshot() const
        {
            noteRead();
            const juce::ScopedLock lock (displayLock);
            return guidePresentation;
        }
        ConnectionRequest pendingConnection() const;
        bool acceptPendingConnection();
        WorkReference connectedWorkReference() const;
        juce::String connectedWorkTitle() const;

        static juce::File transportRoot();
        // Explicit fixture override, before KIRIN_HYPHA_TEST_STORAGE_ROOT and the platform default.
        // An empty File restores automatic resolution. Set only before starting controllers.
        static void placeUnderForTest (const juce::File& root);

    private:
        struct WorkerState;

        void run() override;
        // 画面が読んでいる間だけ 100 ms で映す。読み手がいない間は quietPollMs（期限は PreDisplayLeaseSchedule.h）。
        void noteRead() const noexcept;
        mutable std::atomic<std::uint32_t> lastReadMs { 0 };
        mutable std::atomic<bool> everRead { false };
        bool beingRead() const noexcept;
        void publishDisplay (DisplaySnapshot, GuidePresentationSnapshot);
        void removeOwnLeaseFiles();

        const ClockTap& clockTap;
        const juce::File root;
        mutable juce::CriticalSection identityLock;
        RuntimeIdentity identity;
        WorkReference acceptedWorkReference;
        bool configured = false;
        mutable juce::CriticalSection displayLock;
        DisplaySnapshot display;
        GuidePresentationSnapshot guidePresentation;
        mutable juce::CriticalSection connectionLock;
        ConnectionRequest connectionRequest;
        juce::File ownPresenceFile;
        juce::File ownAcknowledgementFile;
        juce::File ownCapabilityFile;
        std::unique_ptr<WorkerState> workerState;
    };
}
