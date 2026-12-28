// The real Mac audio pump over a private socket pair: an app that pauses is waited for
// and heard again, and a lost helper still ends it. No helper process, tap or window.
#include "AppCompareRefFixture.h"
#include "../src/app_compare/PostAppRateConverter.h"
#include "../src/app_compare/PostHelperAudioIngress.h"
#include "../src/app_compare/PostHelperMacAudioPump.h"
#include "../src/app_compare/PostHelperControlMailbox.h"
#include <cstdio>
#include <thread>
#include <unistd.h>
#include <vector>

namespace wire = kirin::app_compare::wire;
namespace app = hypha::app_compare;
using namespace hypha::tests::app_ref;

namespace
{
const app::PostHelperHello hello { app::PostHelperHelloKind::offer, epoch, identity.sessionLow, identity.sessionHigh };
}

// Stand-ins for the two launch friends: this test admits its own socket.
namespace hypha::app_compare
{
bool verifyPostHelperMacHello (PostHelperMacLaunch& channel, PostHelperSpawnIdentity, std::uint64_t current) noexcept
{
    channel.admittedEpoch = current;
    channel.admittedPid = channel.pid;
    channel.admittedFd = channel.fd;
    channel.admittedHello = hello;
    return true;
}
PostHelperAudioResult forwardVerifiedPostHelperMacAudio (const PostHelperMacLaunch& channel, std::uint64_t,
    RefOutput& output, const RefOutput::Format& admitted, PostHelperRefCommands::CaptureAdmission permission,
    const std::uint8_t* packet, std::size_t size, std::uint64_t nowNs, PostAppRateConverter* rate) noexcept
{
    return forwardAdmittedPostHelperAudio (output, channel.admittedHello, admitted, permission,
                                           packet, size, nowNs, rate);
}
}

namespace
{
bool send (int fd, std::uint32_t sourceHz, std::uint64_t sequence, std::uint64_t captureNs)
{
    constexpr std::uint32_t count = 256, pcm = count * 8u;
    const auto body = static_cast<std::uint32_t> (wire::audioHeaderBytes) + pcm;
    std::vector<std::uint8_t> bytes (4 + wire::headerBytes + body);
    wire::store32 (bytes.data(), static_cast<std::uint32_t> (wire::headerBytes + body));
    if (! wire::writeEnvelope (bytes.data() + 4, wire::headerBytes + body, wire::Kind::audio, identity, body)) return false;
    auto* p = bytes.data() + 4 + wire::headerBytes;
    wire::store64 (p, sequence); wire::store64 (p + 8, (sequence - 1) * count); wire::store64 (p + 16, captureNs);
    wire::store32 (p + 24, count); wire::store32 (p + 28, sourceHz); wire::store32 (p + 32, pcm);
    wire::store32 (p + 36, 1); p[40] = static_cast<std::uint8_t> (stereo);
    p[41] = wire::timestampValid; p[42] = wire::pcmFloat32;
    for (std::uint32_t i = 0; i < count * 2u; ++i) wire::store32 (p + wire::audioHeaderBytes + i * 4u, 0x3e800000u);
    return ::write (fd, bytes.data(), bytes.size()) == static_cast<ssize_t> (bytes.size());
}
// A block is stamped where it began: a little before now, as the tap does.
std::uint64_t uptime()
{
    std::this_thread::sleep_for (std::chrono::milliseconds (8));
    return ::clock_gettime_nsec_np (CLOCK_UPTIME_RAW) - 7000000u;
}

int run (std::uint32_t sourceHz)
{
    using Pump = app::PostHelperMacAudioPump;
    constexpr auto consent = app::PostHelperRefCommands::CaptureAdmission::userPermitted;
    constexpr std::uint64_t maxAge = 200000000;
    int pair[2] {};
    if (::socketpair (AF_UNIX, SOCK_STREAM, 0, pair) != 0) return 1;
    app::PostHelperMacLaunch channel { app::PostHelperMacLaunch::State::spawnedNotAdmitted,
                                       app::PostHelperBundleAdmission::verified, 1234, pair[0] };
    (void) app::verifyPostHelperMacHello (channel, {}, epoch);
    const app::RefOutput::Format admitted { identity, sourceHz, 1, stereo, maxAge, true };
    auto route = std::make_unique<app::RefOutput>();
    app::PostAppRateConverter rate;
    if (sourceHz != 48000 && ! rate.configure (sourceHz, 48000, 2)) return 2;
    if (! route->armQuiescent ({ identity, 48000, 1, stereo, maxAge, true }, epoch, true)) return 3;
    Pump pump;
    const auto turn = [&] { return pump.service (channel, epoch, *route, admitted, consent,
                                                 rate.converting() ? &rate : nullptr); };
    if (! send (pair[1], sourceHz, 1, uptime()) || turn() != Pump::Result::active
        || ! route->productFrameAccepted (epoch)) return 4;
    std::this_thread::sleep_for (std::chrono::milliseconds (1000)); // the app is paused
    if (turn() != Pump::Result::active || ! route->armedForIngress (epoch)) return 5;
    if (pump.currentLeaseIsLive (epoch)) return 6; // quiet proves nothing current
    for (std::uint64_t sequence = 2; sequence <= 4; ++sequence)
        if (! send (pair[1], sourceHz, sequence, uptime()) || turn() != Pump::Result::active) return 7;
    if (! pump.currentLeaseIsLive (epoch) || ! route->productFrameAccepted (epoch) || route->frameExpired()) return 8;
    ::close (pair[1]); // the helper went away
    if (turn() != Pump::Result::retired || route->armed()
        || pump.ending() != app::PostHelperLifecycle::Event::helperClosed) return 9;
    ::close (pair[0]);
    return 0;
}
}

// A quiet app is waited for as long as the helper marks that it is alive; a helper
// that stops, or sound that only arrives too old, ends on a limit. The old sound
// is the converted one (44.1 kHz): the receiver itself refuses it unconverted.
int limits (bool hung, int spacingMs = 200)
{
    const std::uint32_t sourceHz = hung ? 48000u : 44100u;
    using Pump = app::PostHelperMacAudioPump;
    constexpr auto consent = app::PostHelperRefCommands::CaptureAdmission::userPermitted;
    constexpr std::uint64_t maxAge = 200000000;
    int pair[2] {};
    if (::socketpair (AF_UNIX, SOCK_STREAM, 0, pair) != 0) return 1;
    app::PostHelperMacLaunch channel { app::PostHelperMacLaunch::State::spawnedNotAdmitted,
                                       app::PostHelperBundleAdmission::verified, 1234, pair[0] };
    (void) app::verifyPostHelperMacHello (channel, {}, epoch);
    const app::RefOutput::Format admitted { identity, sourceHz, 1, stereo, maxAge, true };
    auto route = std::make_unique<app::RefOutput>();
    app::PostAppRateConverter rate;
    if (! hung && ! rate.configure (sourceHz, 48000, 2)) return 2;
    if (! route->armQuiescent ({ identity, 48000, 1, stereo, maxAge, true }, epoch, true)) return 2;
    Pump pump;
    const auto turn = [&] { return pump.service (channel, epoch, *route, admitted, consent,
                                                 rate.converting() ? &rate : nullptr); };
    const auto mark = [&] { const std::uint32_t zero = 0;
                            return ::write (pair[1], &zero, sizeof (zero)) == static_cast<ssize_t> (sizeof (zero)); };
    if (! mark() || turn() != Pump::Result::active) return 3;
    if (! send (pair[1], sourceHz, 1, uptime()) || turn() != Pump::Result::active) return 4;
    auto result = Pump::Result::active;
    std::uint64_t sequence = 2;
    const auto begin = std::chrono::steady_clock::now();
    while (result == Pump::Result::active && std::chrono::steady_clock::now() - begin < std::chrono::seconds (10))
    {
        std::this_thread::sleep_for (std::chrono::milliseconds (spacingMs));
        if (! hung && ! send (pair[1], sourceHz, sequence++, uptime() - 1000000000u)) return 5;
        result = turn();
    }
    const auto took = std::chrono::steady_clock::now() - begin;
    ::close (pair[1]); ::close (pair[0]);
    if (result != Pump::Result::retired || route->armed()) return 6;
    if (pump.ending() != app::PostHelperLifecycle::Event::timedOut) return 7;
    // A helper with no marks: two seconds. Old sound: its own five.
    if (hung ? took < std::chrono::milliseconds (1500) || took > std::chrono::seconds (4) : took < std::chrono::seconds (4)) return 8;
    return 0;
}

// A helper from another version stays on screen to say so, and nothing runs.
int outdated()
{
    using Admission = app::PostHelperBundleAdmission;
    using Reason = app::PostHelperLifecycle::Reason;
    if (! app::outdatedHelper (Admission::missingProductProtocol) || ! app::outdatedHelper (Admission::incompatibleVersion)
        || app::outdatedHelper (Admission::missing) || app::outdatedHelper (Admission::unverifiedCode)) return 1;
    // The helper of protocol 2 is refused before start and reads as another version, not a failed connection.
    if (! app::outdatedHelper (app::admitPostHelperProtocol (2))
        || app::admitPostHelperProtocol (app::postHelperProductProtocol) != Admission::verified) return 4;
    app::PostHelperControlMailbox mailbox;
    mailbox.presentOutdatedHelper (1);
    const auto shown = mailbox.snapshot();
    if (! mailbox.authenticatedProduct() || shown.phase != app::PostAppSnapshot::Phase::unavailable
        || shown.reason != Reason::helperOutdated) return 2;
    if (mailbox.request (app::PostAppAction::choose) != app::PostAppRequestResult::unavailable
        || mailbox.take (1).has_value()) return 3;
    return 0;
}

int main()
{
    int failed = outdated();
    if (failed) std::printf ("outdated helper: step %d failed\n", failed);
    if (const auto code = limits (false, 1100)) { std::printf ("spaced old sound: step %d failed\n", code); failed |= code; }
    for (const bool hung : { true, false })
    {
        const auto code = limits (hung);
        if (code) std::printf ("%s: step %d failed\n", hung ? "hung helper" : "old sound only", code);
        failed |= code;
    }
    for (const std::uint32_t source : { 48000u, 44100u })
    {
        const auto code = run (source);
        if (code) std::printf ("source %u: step %d failed\n", source, code);
        failed |= code;
    }
    if (! failed) std::printf ("APP pump waits for a quiet app\n");
    return failed ? 1 : 0;
}
