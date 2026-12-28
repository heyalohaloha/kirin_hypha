#pragma once

#include "PostHelperMacBundleInspection.h"
#include "PostHelperLifecycle.h"
#include "PostHelperPrivateSelection.h"
#include "PostHelperAudioIngress.h"
#include <array>
#include <chrono>

#if defined(__APPLE__)
namespace hypha::app_compare
{
class PostAppRateConverter;
enum class PostHelperChoiceRead { idle, pending, confirmed, cancelled, retired };

struct PostHelperMacLaunch
{
    enum class State { notRequested, bundleRejected, endpointFailed, spawnFailed, spawnedNotAdmitted };
    State state = State::notRequested;
    PostHelperBundleAdmission bundle = PostHelperBundleAdmission::missing;
    int pid = -1, fd = -1;

    constexpr PostHelperMacLaunch(State stateIn = State::notRequested,
                                 PostHelperBundleAdmission bundleIn = PostHelperBundleAdmission::missing,
                                 int pidIn = -1, int fdIn = -1) noexcept
        : state(stateIn), bundle(bundleIn), pid(pidIn), fd(fdIn) {}

    PostHelperMacLaunch(const PostHelperMacLaunch&) = delete;
    PostHelperMacLaunch& operator=(const PostHelperMacLaunch&) = delete;

    // Private hello evidence only. Not permission, selected source, a verified
    // receiving owner, or audio. Worker checks current process/peer separately.
    constexpr bool controlAuthenticated(std::uint64_t currentEpoch) const noexcept
    {
        return currentEpoch != 0 && currentEpoch == admittedEpoch
            && fd >= 3 && fd == admittedFd && pid > 1 && pid == admittedPid
            && bundle == PostHelperBundleAdmission::verified;
    }

private:
    std::uint64_t admittedEpoch = 0;
    int admittedPid = -1, admittedFd = -1;
    PostHelperHello admittedHello {};
    PostHelperSpawnIdentity admittedChild {};
public:
    // When the private channel was closed: a child that has not left by then is hung.
    long long closedAtMs = 0;
private:
    bool pickerShown = false, reportedChoice = false, confirmedChoice = false, authorizedStart = false;
    std::array<std::uint8_t, postHelperSelectionBytes> pendingChoice {};
    std::size_t choiceFilled = 0;
    std::chrono::steady_clock::time_point choiceDeadline {};

    friend class PostHelperMacWorkerSession;
    friend bool verifyPostHelperMacHello(PostHelperMacLaunch&, PostHelperSpawnIdentity,
                                         std::uint64_t) noexcept;
    friend PostHelperAudioResult forwardVerifiedPostHelperMacAudio(
        const PostHelperMacLaunch&, std::uint64_t, RefOutput&, const RefOutput::Format&,
        PostHelperRefCommands::CaptureAdmission,
        const std::uint8_t*, std::size_t, std::uint64_t, PostAppRateConverter*) noexcept;
    friend PostHelperChoiceRead pollVerifiedPostHelperChoice(PostHelperMacLaunch&, std::uint64_t, PostHelperSelection&) noexcept;
    friend bool sendVerifiedPostHelperStart(PostHelperMacLaunch&, std::uint64_t) noexcept;
    friend bool requestVerifiedPostHelperClose(const PostHelperMacLaunch&, std::uint64_t) noexcept;
    friend void closePostHelperMacChannel(PostHelperMacLaunch&) noexcept;
};

// Worker only. Consume the launch action from one verified user selection.
// A returned descriptor is not an admitted session. Prove running child and
// private hello first. The owner keeps the fd and must arrange child reaping.
PostHelperMacLaunch launchPostHelperMac(PostHelperLifecycle::Outcome ownerDecision,
                                      std::string_view productVersion, int qosResult = -1) noexcept;

// Still worker only: false means retire the unadmitted child, not retry on
// another endpoint. Success means the control channel only.
bool verifyPostHelperMacHello(PostHelperMacLaunch& launched,
                              PostHelperSpawnIdentity child, std::uint64_t epoch) noexcept;

// Called by the single authenticated producer only after source/capture
// admission and receiver arm. Does not create the state/permission proof.
PostHelperAudioResult forwardVerifiedPostHelperMacAudio(
    const PostHelperMacLaunch&, std::uint64_t currentEpoch, RefOutput&, const RefOutput::Format&,
    PostHelperRefCommands::CaptureAdmission,
    const std::uint8_t*, std::size_t, std::uint64_t nowNs, PostAppRateConverter* rate = nullptr) noexcept;

// On the product worker only, after a locally confirmed picker ID. The
// resulting record still requires an independent same-user/source check.
// Idle is normal while the user chooses. A partial frame has a deadline;
// a retired result never triggers a retry on another endpoint.
PostHelperChoiceRead pollVerifiedPostHelperChoice(PostHelperMacLaunch&, std::uint64_t currentEpoch,
                                  PostHelperSelection&) noexcept;
bool sendVerifiedPostHelperStart(PostHelperMacLaunch&, std::uint64_t currentEpoch) noexcept;
// Recheck the chosen application's birth time and effective user independently
// of the child-supplied record. The DAW, helper and stale PIDs cannot be sources.
bool verifyPostHelperMacSource(const PostHelperMacLaunch&, std::uint64_t currentEpoch,
                               PostHelperSelection) noexcept;

// Only positive evidence of loss (including a recycled PID) means closed.
bool postHelperSourceExited(PostHelperSelection) noexcept;

// Optional nonblocking worker-only close notice after E is disarmed. Always
// close the channel afterward, even on success; this is not a remote ACK.
bool requestVerifiedPostHelperClose(const PostHelperMacLaunch&, std::uint64_t currentEpoch) noexcept;

// Retire by closing just our private channel. Poll the owned child without
// waiting on the message or audio thread. Never signal a reused/global PID.
void closePostHelperMacChannel(PostHelperMacLaunch& launched) noexcept;
bool pollPostHelperMacRetired(PostHelperMacLaunch& launched) noexcept;
}
#endif
