#include "PostHelperMacLaunch.h"

#if defined(__APPLE__)
#include "PostHelperMacHelloIo.h"
#include "PostHelperLanguage.h"
#include "../HyphaLanguage.h"
#include "PostHelperControlMailbox.h"
#include "PostHelperMacProductOwner.h"
#include "PostHelperWorkerDispatch.h"
#include "PostHelperPrivateClose.h"
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstdio>
#include <fcntl.h>
#include <libproc.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

// Darwin exports this SPI from libSystem, without a public spawn.h declaration.
// Weak import so an absent symbol cannot prevent the DAW loading POST.
extern "C" int responsibility_spawnattrs_setdisclaim(posix_spawnattr_t*, int)
    __attribute__((weak_import));

namespace hypha::app_compare
{
namespace
{
constexpr int childControlFd = 3;
constexpr char helperExecutable[] =
    "/Library/Application Support/Kirin Hypha/APP/HyphaAppHelper.app/Contents/MacOS/HyphaAppHelper";

struct PipeEnd final
{
    int fd = -1;
    explicit PipeEnd(int raw) noexcept : fd(raw) {}
    ~PipeEnd() { if (fd >= 0) ::close(fd); }
    PipeEnd(const PipeEnd&) = delete;
    PipeEnd& operator=(const PipeEnd&) = delete;
    int take() noexcept { const auto result = fd; fd = -1; return result; }
};
struct SpawnFiles final
{
    posix_spawn_file_actions_t actions {};
    const int error = posix_spawn_file_actions_init(&actions);
    ~SpawnFiles() { if (! error) posix_spawn_file_actions_destroy(&actions); }
};
struct SpawnAttributes final
{
    posix_spawnattr_t attrs {};
    const int error = posix_spawnattr_init(&attrs);
    ~SpawnAttributes() { if (! error) posix_spawnattr_destroy(&attrs); }
};
}

bool verifyPostHelperLaunchAvailability(PostHelperControlMailbox& mailbox,
                                        std::uint64_t owner, std::string_view version) noexcept
{
    const auto admitted = inspectPostHelperMacBundle(version);
    if (owner != 0 && outdatedHelper(admitted))
        mailbox.presentOutdatedHelper(owner);
    return owner != 0 && admitted == PostHelperBundleAdmission::verified
        && mailbox.activateVerifiedOwner(owner);
}

PostHelperMacLaunch launchPostHelperMac(PostHelperLifecycle::Outcome ownerDecision,
                                      std::string_view productVersion, int qosResult) noexcept
{
    using Result = PostHelperMacLaunch;
    if (ownerDecision.phase != PostHelperLifecycle::Phase::starting
        || ownerDecision.actions != PostHelperLifecycle::launch)
        return {};
    const auto admitted = inspectPostHelperMacBundle(productVersion);
    if (admitted != PostHelperBundleAdmission::verified)
        return {Result::State::bundleRejected, admitted};

    int endpoints[2] {-1, -1};
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, endpoints) != 0)
        return {Result::State::endpointFailed, admitted};
    const PipeEnd initialParent(endpoints[0]), initialChild(endpoints[1]);
    if (::fcntl(initialParent.fd, F_SETFD, FD_CLOEXEC) != 0
        || ::fcntl(initialChild.fd, F_SETFD, FD_CLOEXEC) != 0)
        return {Result::State::endpointFailed, admitted};
    PipeEnd parent(::fcntl(initialParent.fd, F_DUPFD_CLOEXEC, 10));
    const PipeEnd child(::fcntl(initialChild.fd, F_DUPFD_CLOEXEC, 10));
    const int noSignal = 1;
    if (parent.fd < 0 || child.fd < 0
        || ::setsockopt(parent.fd, SOL_SOCKET, SO_NOSIGPIPE, &noSignal, sizeof(noSignal)) != 0)
        return {Result::State::endpointFailed, admitted};
    // macOS gives a local stream 8 KB, about 21 ms of stereo at 48 kHz: one busy
    // turn on either side would end the comparison. This only adds room; the
    // receiver still refuses anything older than its own limit.
    for (const int end : {parent.fd, child.fd})
        for (const int option : {SO_SNDBUF, SO_RCVBUF})
            for (int roomBytes = 256 * 1024; roomBytes > 8 * 1024; roomBytes /= 2)
                if (::setsockopt(end, SOL_SOCKET, option, &roomBytes, sizeof(roomBytes)) == 0) break;
    const auto capacity = [](int fd, int option) {
        int bytes = 0;
        socklen_t size = sizeof(bytes);
        return ::getsockopt(fd, SOL_SOCKET, option, &bytes, &size) == 0 ? bytes : -1;
    };
    std::fprintf(stderr, "Hypha APP qos=%d parent snd/rcv=%d/%d child snd/rcv=%d/%d bytes\n",
                 qosResult, capacity(parent.fd, SO_SNDBUF), capacity(parent.fd, SO_RCVBUF),
                 capacity(child.fd, SO_SNDBUF), capacity(child.fd, SO_RCVBUF));
    // Both ends. On macOS a large MSG_DONTWAIT send still sleeps while the
    // peer is held up unless the socket itself is nonblocking; the helper
    // inherits this flag with the descriptor (audit v392o, 320 ms measured).
    for (const int end : {parent.fd, child.fd})
    {
        const auto flags = ::fcntl(end, F_GETFL);
        if (flags < 0 || ::fcntl(end, F_SETFL, flags | O_NONBLOCK) < 0)
            return {Result::State::endpointFailed, admitted};
    }

    SpawnFiles files;
    SpawnAttributes attributes;
    // Do not pass the DAW's file descriptors or injected environment into
    // the helper. Only the private control descriptor is inherited, and the one
    // environment entry is the screen's language, written here.
    if (files.error || attributes.error
        || posix_spawn_file_actions_adddup2(&files.actions, child.fd, childControlFd) != 0
        || posix_spawnattr_setflags(&attributes.attrs, POSIX_SPAWN_CLOEXEC_DEFAULT) != 0
        // Attribute the system audio prompt to the signed helper's own usage
        // description. Keep the DAW as parent and retain the private fd checks.
        || responsibility_spawnattrs_setdisclaim == nullptr
        || responsibility_spawnattrs_setdisclaim(&attributes.attrs, 1) != 0)
        return {Result::State::spawnFailed, admitted};

    char argv0[] = "HyphaAppHelper";
    char mode[] = "--product-private-fd";
    char descriptor[] = "3";
    char* const argv[] {argv0, mode, descriptor, nullptr};
    char* const environment[] {const_cast<char*>(postHelperLanguageEntry(
        i18n::current() == i18n::Language::japanese)), nullptr};
    pid_t pid = -1;
    if (::posix_spawn(&pid, helperExecutable, &files.actions, &attributes.attrs,
                      argv, environment) != 0 || pid <= 1)
        return {Result::State::spawnFailed, admitted};
    // Close the duplicate child endpoints on return. The returned PID is
    // only a handle for birth/code/hello admission and eventual waitpid.
    return {Result::State::spawnedNotAdmitted, admitted, pid, parent.take()};
}

void yieldPostHelperActivation() noexcept;

bool verifyPostHelperMacHello(PostHelperMacLaunch& launched,
                              PostHelperSpawnIdentity child, std::uint64_t epoch) noexcept
{
    if (launched.state != PostHelperMacLaunch::State::spawnedNotAdmitted
        || launched.admittedEpoch != 0 || launched.bundle != PostHelperBundleAdmission::verified
        || launched.fd < 3 || launched.pid != child.pid || epoch == 0
        || ! verifyRunningPostHelper(child))
        return false;

    std::array<std::uint64_t, 2> challenge {};
    arc4random_buf(challenge.data(), sizeof(challenge));
    const auto deadline = std::chrono::steady_clock::now() + postHelperHelloTimeout;
    const PostHelperHello offer {PostHelperHelloKind::offer, epoch, challenge[0], challenge[1]};
    std::array<std::uint8_t, postHelperHelloBytes> frame {};
    PostHelperHello reply {};
    // Asks the host's main thread to let the helper come forward; never waits.
    yieldPostHelperActivation();
    if (! writePostHelperHello(frame.data(), frame.size(), offer)
        || ! exchangePostHelperHelloBytes(launched.fd, frame, false, deadline)
        || ! exchangePostHelperHelloBytes(launched.fd, frame, true, deadline)
        || ! readPostHelperHello(frame.data(), frame.size(), reply))
        return false;
    if (! admitPostHelperHello(offer, reply, verifyRunningPostHelper(child)))
        return false;
    launched.admittedPid = launched.pid;
    launched.admittedFd = launched.fd;
    launched.admittedEpoch = epoch;
    launched.admittedHello = offer;
    launched.admittedChild = child;
    return true;
}

PostHelperAudioResult forwardVerifiedPostHelperMacAudio(
    const PostHelperMacLaunch& launched, std::uint64_t currentEpoch, RefOutput& output,
    const RefOutput::Format& admitted, PostHelperRefCommands::CaptureAdmission permission,
    const std::uint8_t* packet, std::size_t size,
    std::uint64_t nowNs, PostAppRateConverter* rate) noexcept
{
    if (! launched.controlAuthenticated(currentEpoch))
        return PostHelperAudioResult::inactive;
    return forwardAdmittedPostHelperAudio(output, launched.admittedHello, admitted, permission,
                                         packet, size, nowNs, rate);
}

PostHelperChoiceRead pollVerifiedPostHelperChoice(PostHelperMacLaunch& launched,
                                  std::uint64_t currentEpoch, PostHelperSelection& selected) noexcept
{
    using Clock = std::chrono::steady_clock;
    using Result = PostHelperChoiceRead;
    selected = {};
    const auto now = Clock::now();
    auto& bytes = launched.pendingChoice;
    auto& used = launched.choiceFilled;
    const auto reject = [&]() noexcept
    {
        bytes.fill(0);
        used = 0;
        return Result::retired;
    };
    if (! launched.controlAuthenticated(currentEpoch) || launched.reportedChoice
        || (used != 0 && now >= launched.choiceDeadline))
        return reject();
    const auto received = ::recv(launched.fd, bytes.data() + used, bytes.size() - used, MSG_DONTWAIT);
    if (received < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        return used != 0 ? Result::pending : Result::idle;
    if (received <= 0)
        return reject();
    if (used == 0)
        launched.choiceDeadline = now + postHelperHelloTimeout;
    used += static_cast<std::size_t>(received);
    if (Clock::now() >= launched.choiceDeadline)
        return reject();
    if (used != bytes.size())
        return Result::pending;
    if (! verifyRunningPostHelper(launched.admittedChild))
        return reject();
    PostHelperSelection shown {};
    if (readPostHelperSelection(bytes.data(),bytes.size(),launched.admittedHello,PostHelperSelectionKind::shown,shown))
    {
        if (launched.pickerShown) return reject();
        launched.pickerShown = true;
        bytes.fill(0); used=0;
        return Result::pending; // next frame remains the one-shot explicit choice
    }
    if (!launched.pickerShown) return reject();
    PostHelperSelection cancelled {};
    const bool confirmed = readPostHelperSelection(bytes.data(), bytes.size(), launched.admittedHello,
                                                   PostHelperSelectionKind::selected, selected);
    const bool wasCancelled = ! confirmed
        && readPostHelperSelection(bytes.data(), bytes.size(), launched.admittedHello,
                                  PostHelperSelectionKind::cancelled, cancelled);
    if (! confirmed && ! wasCancelled)
        return reject();
    bytes.fill(0);
    used = 0;
    // This message ends the one-shot choice lane even when no source was selected.
    launched.reportedChoice = true;
    launched.confirmedChoice = confirmed;
    return confirmed ? Result::confirmed : Result::cancelled;
}

bool sendVerifiedPostHelperStart(PostHelperMacLaunch& launched, std::uint64_t currentEpoch) noexcept
{
    if (! launched.controlAuthenticated(currentEpoch)
        || ! launched.confirmedChoice || launched.authorizedStart
        || ! verifyRunningPostHelper(launched.admittedChild))
        return false;
    launched.authorizedStart = true; // never retransmit a possibly partial start
    std::array<std::uint8_t, postHelperSelectionBytes> frame {};
    const auto deadline = std::chrono::steady_clock::now() + postHelperHelloTimeout;
    return writePostHelperSelection(frame.data(), frame.size(), launched.admittedHello,
                                     {PostHelperSelectionKind::start})
        && exchangePostHelperHelloBytes(launched.fd, frame, false, deadline)
        && verifyRunningPostHelper(launched.admittedChild);
}

bool verifyPostHelperMacSource(const PostHelperMacLaunch& launched, std::uint64_t currentEpoch,
                               PostHelperSelection source) noexcept
{
    if (! launched.controlAuthenticated(currentEpoch) || ! validPostHelperSelection(source)
        || source.kind != PostHelperSelectionKind::selected
        || static_cast<int>(source.pid) == ::getpid() || static_cast<int>(source.pid) == launched.pid)
        return false;
    struct proc_bsdinfo info {};
    const auto bytes = ::proc_pidinfo(static_cast<int>(source.pid), PROC_PIDTBSDINFO, 0,
                                     &info, static_cast<int>(sizeof(info)));
    return bytes == static_cast<int>(sizeof(info)) && info.pbi_pid == source.pid
        && info.pbi_uid == ::geteuid() && info.pbi_start_tvsec == source.birthSeconds
        && info.pbi_start_tvusec == source.birthMicros;
}

bool postHelperSourceExited(PostHelperSelection source) noexcept
{
    if (! validPostHelperSelection(source) || source.kind != PostHelperSelectionKind::selected)
        return false;
    struct proc_bsdinfo info {};
    const auto count = ::proc_pidinfo(static_cast<int>(source.pid), PROC_PIDTBSDINFO, 0,
                                     &info, static_cast<int>(sizeof(info)));
    if (count <= 0) return errno == ESRCH;
    return count == static_cast<int>(sizeof(info)) && info.pbi_pid == source.pid
        && (info.pbi_start_tvsec != source.birthSeconds || info.pbi_start_tvusec != source.birthMicros);
}

bool requestVerifiedPostHelperClose(const PostHelperMacLaunch& launched,
                                    std::uint64_t currentEpoch) noexcept
{
    if (! launched.controlAuthenticated(currentEpoch))
        return false;
    std::array<std::uint8_t, postHelperHelloBytes> frame {};
    if (! writePostHelperPrivateClose(frame.data(), frame.size(), launched.admittedHello))
        return false;
    // One best-effort write. A full socket or partial delivery never delays
    // the caller's channel close. The helper treats incomplete frame + EOF as
    // owner loss; a successful send is not an acknowledgement.
    return ::send(launched.fd, frame.data(), frame.size(), MSG_DONTWAIT)
        == static_cast<ssize_t>(frame.size());
}

namespace
{
long long retireClockMs() noexcept
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
}

void closePostHelperMacChannel(PostHelperMacLaunch& launched) noexcept
{
    launched.admittedEpoch = 0;
    launched.admittedHello = {};
    launched.admittedChild = {};
    launched.pickerShown = launched.reportedChoice = launched.confirmedChoice = launched.authorizedStart = false;
    launched.pendingChoice.fill(0);
    launched.choiceFilled = 0;
    launched.choiceDeadline = {};
    launched.admittedFd = launched.admittedPid = -1;
    if (launched.fd >= 3)
    {
        const auto fd = launched.fd;
        launched.fd = -1;
        ::close(fd);
    }
    if (launched.pid > 1 && launched.closedAtMs == 0)
        launched.closedAtMs = retireClockMs();
}

bool pollPostHelperMacRetired(PostHelperMacLaunch& launched) noexcept
{
    if (launched.fd >= 3)
        return false; // don't release while the private connection is open
    if (launched.pid <= 1)
        return true;
    int status = 0;
    const auto result = ::waitpid(launched.pid, &status, WNOHANG);
    if (result == launched.pid || (result < 0 && errno == ECHILD))
    {
        launched.pid = -1;
        launched.state = PostHelperMacLaunch::State::notRequested;
        return true;
    }
    // Our own unreaped child, so the pid cannot be anyone else's. It had its
    // channel closed two seconds ago and is still here: end it, then collect it.
    if (result == 0 && launched.closedAtMs != 0 && retireClockMs() - launched.closedAtMs >= 2000)
        (void) ::kill(launched.pid, SIGKILL);
    return false;
}
}
#endif
