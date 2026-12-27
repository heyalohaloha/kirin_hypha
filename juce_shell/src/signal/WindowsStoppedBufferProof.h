#pragma once
#include <cstdint>
namespace hypha::signal_product::windows_stopped
{
// Proposal for a native host adapter. No device route or authorization is created by
// a DAW name, a current block size, third-party configuration or a stopped audio callback.
using Id = std::uint64_t;
enum class Host : std::uint8_t { studioPro, sonar };
enum class Method : std::uint8_t { none, exactOpenedDriver, liveSessionApi, callbackSize, operatingSystemDefault, settingsText };
enum class Stage : std::uint8_t { noStoppedProcessing, needNativeSetting, settingMoved, needIndependentClock, exactPairUnknown, diagnosticOnly };

struct Callback {
    Host host;
    Id hostInstance, processGeneration, prepare, clock;
    Id currentNs;
    std::uint32_t rate, frames;
    bool currentStopped, stereo, bypassed, offline;
};
struct Readback {
    Method method;
    Host host;
    Id hostInstance, processGeneration, prepare, clock, device, driverSession, driverRevision, observedAtNs;
    std::uint32_t rate, configuredFrames;
    bool boundToDawOwnedDriver;
};
struct Pair {
    Id preSerial, postSerial, currentClock, route;
    bool sameStoppedChain, independentQuietOutput;
};
struct Assessment {
    Stage stage;
    std::uint32_t reportedConfiguredFrames;
    Id device;
    // A true native observation may be handed to qualification, not asked to emit.
    // The current U07 table, host-format constraints and all output barriers still own admission.
};
constexpr bool authoritative(Method source) noexcept
{
    return source == Method::exactOpenedDriver || source == Method::liveSessionApi;
}
constexpr bool matches(const Readback& e, const Callback& c) noexcept
{
    return authoritative(e.method) && e.boundToDawOwnedDriver && e.host == c.host
        && e.hostInstance == c.hostInstance && e.processGeneration == c.processGeneration
        && e.prepare == c.prepare && e.clock == c.clock
        && e.device && e.driverSession && e.driverRevision && e.observedAtNs && e.observedAtNs <= c.currentNs
        && c.currentNs - e.observedAtNs <= 250000000
        && e.rate == c.rate && e.configuredFrames && e.configuredFrames <= 4096;
}
constexpr bool unchanged(const Readback& a, const Readback& b) noexcept
{
    return a.method == b.method && a.host == b.host && a.hostInstance == b.hostInstance
        && a.processGeneration == b.processGeneration && a.prepare == b.prepare
        && a.clock == b.clock && a.device == b.device && a.driverSession == b.driverSession
        && a.driverRevision == b.driverRevision && a.rate == b.rate && a.configuredFrames == b.configuredFrames
        && b.observedAtNs > a.observedAtNs;
}
constexpr Assessment inspect(const Callback& c, const Readback& one,
                             const Readback& two, bool independentClock, const Pair& pair) noexcept
{
    if (!c.currentStopped || !c.stereo || c.bypassed || c.offline || !c.frames || !c.rate
        || !c.clock || !c.hostInstance || !c.processGeneration || !c.prepare)
        return { Stage::noStoppedProcessing,0,0 };
    if (!matches(one,c)) return { Stage::needNativeSetting,0,0 };
    if (!matches(two,c) || !unchanged(one,two)) return { Stage::settingMoved,0,0 };
    if (!independentClock) return { Stage::needIndependentClock,two.configuredFrames,two.device };
    if (!pair.preSerial || !pair.postSerial || pair.preSerial == pair.postSerial
        || pair.currentClock != c.clock || !pair.route || !pair.sameStoppedChain || !pair.independentQuietOutput)
        return { Stage::exactPairUnknown,two.configuredFrames,two.device };
    return { Stage::diagnosticOnly,two.configuredFrames,two.device };
}
}
