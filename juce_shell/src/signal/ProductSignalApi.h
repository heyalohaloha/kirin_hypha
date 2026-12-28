#pragma once
#include "ProductSignalTypes.h"
#include "kirin_hypha_capture_clock.h"
#include <type_traits>
#include <cstring>
#include <limits>

namespace hypha::signal_product
{
// No C++ object or Rust port crosses this boundary. Handles combine a
// non-reused serial with a slot index. Only borrowed PCM and fixed-layout
// values enter a render callback. All mutations except revoke are off RT.
// Same fixed-width tag as measure_probe_stages::WitnessObservation.
// A missing observer is not a silent observer. Never cast a tag to bool.
enum class WitnessObservation : std::uint8_t
{
    unobserved = 0, quiet = 1, heard = 2, invalid = 3,
    // Live registered input, no sample correspondence: positive-only.
    unsynchronised = 4
};
// Local, read-only geometry. This does not extend SignalBridgeV1 or
// substitute for a configured buffer, device identity, or a start grant.
enum class CubaseSchedulingMode : std::uint8_t { unknown, realtime, prefetch, offline };
struct ObservedStoppedGeometryV1
{
    static constexpr Word requiredBlocks = 8;
    static constexpr const char* tag = "cubaseStoppedRenderV1";
    Word prepare {}, clockEpoch {}, observedAt {};
    Word firstRender {}, endRender {};
    Word stoppedPosition {};
    std::uint32_t pid {}, rate {}, frames {};
    std::uint8_t clockSource {}, channels {}, precision {};
    // Not populated from !offline or from callback arrival time.
    CubaseSchedulingMode blockMode { CubaseSchedulingMode::unknown };
    bool hostContinuousTimeValid {};
};

struct CubasePairedRouteEvidenceV1
{
    // Must be provided by an independent route/clock observer; never derived
    // from equal block counts, displayed track names or the two timestamps.
    Word pairEpoch {}, preSerial {}, postSerial {}, sharedClockOrigin {};
    Word preTopology {}, postTopology {};
    std::uint8_t preRoute {}, postRoute {};
    Word prePrepare {}, postPrepare {}, preClockEpoch {}, postClockEpoch {};
    Word downstreamBegin {}, downstreamEnd {}, observedAt {};
    // Only an independent native observer can bind the same ordered
    // PRE→POST sequence to the compared range and clock origin.
    Word orderedBegin {}, orderedEnd {};
    bool orderedNativePair {};
    std::uint32_t pid {};
    bool verifiedBundles {}, independentDownstreamQuiet {};
};

struct CubaseGeometryRegistrationV1
{
    EndpointIdentity endpoint {};
    ObservedStoppedGeometryV1 observation {};
};
enum class CubaseGeometryProof : std::uint8_t { rejected, oneShotObservedOnly, observedOnly };
CubaseGeometryProof compareCubaseStoppedGeometry (const CubaseGeometryRegistrationV1& pre,
    const CubaseGeometryRegistrationV1& post, const CubasePairedRouteEvidenceV1&, Word now) noexcept;

struct NativeBlockFacts
{
    Word tick {}, prepare {};
    std::int64_t position {}, render {};
    std::uint32_t frames {}, rate {};
    std::uint8_t channels {}, wrapper {}, precision {}, transport {}, recording {},
        offline {}, bypass {}, busy {}, positionValid {}, source {};
    // Kind of processing of this block: 0 not reported, else Steinberg ProcessModes + 1.
    std::uint8_t processing {};
    std::uint8_t released {}; // POST: its hold lets the output go; the command ends before this block
};
struct EndpointLease { Word serial {}, run {}; std::uint32_t slot {}; Word action {}; };
struct Status
{
    Word generation {}, reportStamp {};
    float peak {};
    std::int16_t level {};
    std::uint8_t stage {}, tail {}, started {};
    std::uint8_t available {}, ready {}, owns {}, revoked {};
    // Informational only; never a replacement for routing evidence.
    WitnessObservation witnessTrip { WitnessObservation::unobserved };
    std::uint8_t otherMeasurement {};
};
struct ProgramSpec
{
    Word id {}, seed {};
    double hz {}, peak {};
    std::uint32_t frames {}, repeats {}, wave {}, purpose {};
    std::array<std::uint8_t, 32> digest {};
};
struct NativeResult
{
    Word run {}, plan {}, receipt {}, generation {};
    double value {}, low {}, high {}, hz {};
    std::uint32_t kind {}, count {};
    Word session {}, seed {}, frames {};
    double peak {};
    std::uint32_t ordinal {}, measured {}, total {}, missing {}, finished {}, qualifier {};
    std::array<std::uint8_t, 32> digest {};
    double measuredInput {};
    std::array<std::array<double, 5>, 3> levels {};
    std::array<std::array<double, 11>, 32> curve {};
    // Cumulative unavailable controls, never permission to claim or emit
    // an extra result. Both consumers verify the exact size before reading.
    std::uint32_t gaps {}, projectionCount {};
    // Of `missing`: recipes that offered nothing to measure.
    std::uint32_t unfound {};
    // Planned time of the items not finished yet; the screen corrects it by the observed pace.
    std::uint32_t remainingMs {};
    // Non-RT, tagged by kind: 42 uses two rows per input (orders 2..64,
    // masks in curve[i][3:5]); 23 uses [rows, columns, hop] followed by
    // [Hz, presence mask, 16 observed dB slots] for each decay band.
    std::array<std::array<float, 32>, 32> folds {};

};
static_assert (sizeof (ProgramSpec) == 80 && sizeof (NativeResult) == 7216);
struct RunSpec
{
    Word plan {}, revision {}, pair {};
    char preId[65] {}, project[65] {};
    std::int16_t peakCentidB {};
    std::uint8_t automatic {};
    ProgramSpec program {};
};
enum Command : std::uint32_t { inspect = 0, press = 1, stop = 2, releaseTail = 3 };
enum RenderResult : std::uint32_t { passive = 0, isolated = 1, muted = 2, revoked = 4 };
// POST's release word, also on a block that its command no longer cleared:
// 8 next take follows, 16/32 marks, 64 the command has ended its own mute.
inline constexpr std::uint32_t releaseWordBits = 0xffffff78u;
struct SignalBridgeV1
{
    std::uint32_t abiVersion, structSize, identitySize, factsSize, specSize, leaseSize, statusSize;
    Word (*registerEndpoint) (const EndpointIdentity*) noexcept;
    Word (*preparePair) (Word, const RunSpec*) noexcept;
    std::uint32_t (*acquireTrial) (Word, EndpointLease*) noexcept;
    std::uint32_t (*publish) (const EndpointLease*) noexcept;
    std::uint32_t (*process32) (const EndpointLease*, const NativeBlockFacts*, float*, float*) noexcept;
    std::uint32_t (*process64) (const EndpointLease*, const NativeBlockFacts*, double*, double*) noexcept;
    std::uint32_t (*control) (const EndpointLease*, std::uint32_t, Word, Word, Status*) noexcept;
    void (*revoke) (const EndpointLease*) noexcept;
    void (*detach) (Word) noexcept;
    void (*collectRetired) () noexcept;
    std::uint32_t (*witnessIndex) (Word) noexcept;
    std::uint32_t (*readResult) (Word, NativeResult*, std::uint32_t) noexcept;
    void (*observeInput) (Word, std::uint32_t, const NativeBlockFacts*, std::uint8_t) noexcept;
    void (*observeHost) (Word, Word) noexcept; // message thread, original observed timestamp only
    std::uint32_t (*reobserve) (Word, const EndpointIdentity*) noexcept; // same serial, new callback size
};
using GetBridge = const SignalBridgeV1* (*) () noexcept;
constexpr std::uint32_t bridgeVersion = 3; // exact layout check rejects older bundles
static_assert (std::is_standard_layout_v<SignalBridgeV1> && std::is_trivially_copyable_v<EndpointIdentity>);
static_assert (std::is_standard_layout_v<NativeBlockFacts> && std::is_trivially_copyable_v<NativeBlockFacts>);
inline bool valid (const SignalBridgeV1* api) noexcept
{
    return api && api->abiVersion == bridgeVersion && api->structSize == sizeof (SignalBridgeV1)
        && api->identitySize == sizeof (EndpointIdentity) && api->factsSize == sizeof (NativeBlockFacts)
        && api->specSize == sizeof (RunSpec) && api->leaseSize == sizeof (EndpointLease)
        && api->statusSize == sizeof (Status) && api->registerEndpoint && api->preparePair
        && api->acquireTrial && api->publish && api->process32 && api->process64 && api->control
        && api->revoke && api->detach && api->collectRetired
        && api->witnessIndex && api->readResult && api->observeInput && api->observeHost && api->reobserve;
}
template <size_t N> bool complete (const char (&text)[N]) noexcept
{
    if (! *text) return false;
    const auto* end = static_cast<const char*> (std::memchr (text, 0, N));
    if (! end) return false;
    for (++end; end < text + N; ++end) if (*end) return false;
    return true;
}
template <size_t N> bool put (char (&dest)[N], const juce::String& value)
{
    const auto size = value.getNumBytesAsUTF8();
    if (! size || size >= N) return false;
    std::memset (dest, 0, N);
    std::memcpy (dest, value.toRawUTF8(), size);
    return complete (dest);
}
inline std::optional<CubaseGeometryRegistrationV1> stageCubaseGeometryRegistration (
    const EndpointIdentity& endpoint, const ObservedStoppedGeometryV1& observation) noexcept
{
    // Caller matches the native Windows Cubase executable. Never convert
    // measured geometry into product buffer or device identity.
    const auto& h = endpoint.host;
    if (! endpoint.process || endpoint.process != observation.pid || endpoint.post > 1
        || ! complete (endpoint.build) || ! complete (endpoint.project) || ! complete (endpoint.instance)
        || ! complete (h.os) || ! complete (h.arch) || ! complete (h.executable) || ! complete (h.version)
        || h.wrapper != 2 || ! h.prepare || ! h.clockEpoch || h.clockSource != 1
        || h.buffer || h.deviceIdentity || endpoint.route || endpoint.topology
        || h.prepare != observation.prepare || h.clockEpoch != observation.clockEpoch
        || h.frames != observation.frames || h.rate != observation.rate
        || h.channels != observation.channels || h.precision != observation.precision
        || h.clockSource != observation.clockSource)
        return std::nullopt;
    return CubaseGeometryRegistrationV1 { endpoint, observation };
}

inline bool sameHost (const HostEvidence& a, const HostEvidence& b) noexcept
{
    return a.deviceIdentity == b.deviceIdentity && a.rate == b.rate && a.buffer == b.buffer && a.frames == b.frames
        && a.precision == b.precision && a.channels == b.channels && a.wrapper == b.wrapper
        && a.clockSource == b.clockSource && ! std::strcmp (a.os, b.os) && ! std::strcmp (a.arch, b.arch)
        && ! std::strcmp (a.executable, b.executable) && ! std::strcmp (a.version, b.version);
}
// The same Hypha on the same track whose DAW only changed how large its callbacks are, or
// only started them over. Never the master: its quiet is what proves the route behind it.
inline bool onlyCallbackSizeChanged (const EndpointIdentity& was, const EndpointIdentity& now) noexcept
{
    auto host = now.host;
    host.frames = was.host.frames;
    return was.route != 2 && now.route == was.route && now.topology == was.topology && now.wired == was.wired && now.post == was.post
        && now.process == was.process && now.host.prepare == was.host.prepare && sameHost (was.host, host)
        && ! std::strcmp (now.build, was.build) && ! std::strcmp (now.project, was.project)
        && ! std::strcmp (now.instance, was.instance);
}
// Everything but the name. A tick that could not read the name may wait for it only while
// nothing it has already read has changed: a master that was muted goes at once. A new callback
// size waits too, since the registry keeps that registration once the name is read again.
inline bool sameButName (const EndpointIdentity& was, const EndpointIdentity& now) noexcept
{
    auto named = now;
    std::memcpy (named.project, was.project, sizeof (named.project));
    std::memcpy (named.instance, was.instance, sizeof (named.instance));
    named.wired = was.wired; // the way out is read after the name, so it is not yet a change
    if (onlyCallbackSizeChanged (was, named)) return true;
    return sameHost (was.host, now.host) && was.host.prepare == now.host.prepare
        && was.host.clockEpoch == now.host.clockEpoch && was.route == now.route && was.topology == now.topology;
}
// The name an endpoint is registered under, for a tick whose name is in use. Everything else is still read.
inline bool takeName (const EndpointIdentity& was, EndpointIdentity& now) noexcept
{
    if (was.post != now.post || was.host.prepare != now.host.prepare || ! was.instance[0]) return false;
    std::memcpy (now.project, was.project, sizeof now.project);
    std::memcpy (now.instance, was.instance, sizeof now.instance);
    return true;
}
// Stopped as before, but its blocks are not steady yet: the first ones after a gap or in a new
// callback size. Only this wait is new; the audio side has already withdrawn its own test signal.
inline bool sameUntilSteady (const EndpointIdentity& was, const HostEvidence& now) noexcept
{
    return was.route != 2 && was.host.prepare == now.prepare && was.host.rate == now.rate
        && was.host.channels == now.channels && was.host.precision == now.precision
        && was.host.wrapper == now.wrapper && was.host.clockSource == now.clockSource;
}
// Stopped blocks that carry no render stamp: a VST3 host without continuous time, or either format
// where the plug-ins count apart. AAX always has its own.
constexpr bool stoppedPairFormat (std::uint32_t wrapper) noexcept { return wrapper == 1 || wrapper == 2; }
inline bool observed (const HostEvidence& h) noexcept
{
    return h.prepare && h.clockEpoch && h.deviceIdentity && h.rate >= 8000 && h.rate <= 384000
        && h.frames && h.frames <= 4096 && h.buffer && h.buffer <= 4096
        && (h.channels == 1 || h.channels == 2) && (h.precision == 32 || h.precision == 64)
        && h.wrapper >= 1 && h.wrapper <= 3
        && (h.clockSource == (h.wrapper == 1 ? 2 : h.wrapper == 2 ? 1 : 3)
            || (stoppedPairFormat (h.wrapper) && h.clockSource == KIRIN_HYPHA_CLOCK_STOPPED_PAIR))
        && complete (h.os) && complete (h.arch) && complete (h.executable) && complete (h.version);
}
}
#if ! KIRIN_HYPHA_PRE_DISPLAY
 #if JUCE_WINDOWS
  #define HYPHA_SIGNAL_EXPORT __declspec(dllexport)
 #else
  #define HYPHA_SIGNAL_EXPORT __attribute__((visibility("default"),used))
 #endif
extern "C" HYPHA_SIGNAL_EXPORT const hypha::signal_product::SignalBridgeV1* kirin_hypha_product_signal_v1() noexcept;
#endif
