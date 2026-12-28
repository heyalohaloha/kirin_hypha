#pragma once
#include "ProductSignalTypes.h"
#include "MacDiagnosticBufferCache.h"
namespace hypha::live_compare { class ReaperPdcAdapter; }
namespace hypha::signal_product
{
// userConfirmed: the user's explicit choice for this preparation (ConfirmedDeviceBuffer.h).
enum class BufferSource : std::uint8_t { unknown, reaper, logicDevice, cubaseDriver, playbackEngine, userConfirmed };
struct BufferEvidence
{
    std::uint32_t frames {};
    Word deviceIdentity {}, generation {}, observedAtNs {};
    BufferSource source {};
    bool valid {};
    std::uint8_t route {};
    Word topology {};
};
// A format change during a non-RT HAL observation invalidates that observation.
constexpr bool matchingNominalRates (double wanted, double first, double last) noexcept
{
    return wanted >= 8000.0 && wanted <= 384000.0 && first == wanted && last == wanted;
}
// A geometry-only observation is never an admitted source.
constexpr bool freshConfiguredBuffer (const BufferEvidence& e, Word prepare, Word now,
                                      Word expectedDevice = 0) noexcept
{
    constexpr Word maxAgeNs = 250000000;
    return e.valid && (e.source == BufferSource::logicDevice || e.source == BufferSource::reaper
                       || e.source == BufferSource::playbackEngine || e.source == BufferSource::userConfirmed)
        && prepare && e.generation == prepare && e.deviceIdentity
        && (! expectedDevice || e.deviceIdentity == expectedDevice)
        && e.frames && e.frames <= 4096
        && e.observedAtNs && now >= e.observedAtNs && now - e.observedAtNs <= maxAgeNs;
}

// The first and post-device-query reads must describe one native callback epoch.
constexpr bool sameStoppedProcessingShape (const HostEvidence& before, const HostEvidence& after) noexcept
{
    return before.prepare == after.prepare && before.clockEpoch == after.clockEpoch
        && before.wrapper == after.wrapper && before.rate == after.rate
        && before.frames == after.frames && before.channels == after.channels
        && before.precision == after.precision && before.clockSource == after.clockSource;
}

// Read off the audio thread for per-host, per-wrapper comparison with the DAW setting.
MacDeviceBufferCandidate readMacDeviceBufferCandidate (const HostEvidence&);
bool isWindowsVst3WithoutDeviceBufferReadback (const HostEvidence&) noexcept;
bool isWindowsProToolsAaxWithoutDeviceBufferReadback (const HostEvidence&) noexcept;
bool isCubaseStoppedRenderHost (const HostEvidence&) noexcept;
BufferEvidence readHostBuffer (const HostEvidence&, live_compare::ReaperPdcAdapter&, bool separateLogicAu = false);
}
