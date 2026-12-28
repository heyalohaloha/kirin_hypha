#pragma once
#include "HostAuxiliaryClock.h"
#include "HostClockContinuity.h"
#include "HyphaClockSourceContract.h"
#include "live_compare/LiveCompareLoop.h"
#include <cstdint>

namespace hypha
{
// Raw host observations. Optional presentation values are not qualified PDC authority.
struct Vst3RawBlockTiming
{
    int processMode = -1; // raw Steinberg ProcessModes; -1 means not reported
    std::uint64_t systemTimeNs {};
    bool systemTimeValid {};
};
struct HostProcessClock
{
    bool playing = false;
    bool hasPosition = false;
    std::uint8_t clockSource = 0;
    std::int64_t positionSamples = 0;
    bool hasClockEnd = false;
    std::int64_t clockStartSamples = 0;
    std::int64_t clockEndSamples = 0;
    std::uint8_t presentationSource = 0;
    bool inputPresentationValid = false;
    std::uint32_t inputPresentationSamples = 0;
    bool outputPresentationValid = false;
    std::uint32_t outputPresentationSamples = 0;
    live_compare::LoopContext loop; // observations, never native sample-range authority
    HostAuxiliaryClock auxiliary;
    // POST only: the wall clock as its callback began, for the chain timing display
    // (LiveCompareChainTiming.h). Zero for PRE, which reads its clock after its own work.
    std::uint64_t callbackNanos = 0;
    Vst3RawBlockTiming vst3BlockTiming {};
    // Both roles. Never substitute this Watch timestamp for chain timing.
    std::uint64_t watchIngressNanos = 0;
    // VST3 outside a realtime block: a stop it reports is shown, but proves nothing.
    bool stopUnproven = false;
};
}
