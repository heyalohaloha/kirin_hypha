#pragma once
namespace hypha::signal_product
{
// Message-thread wakeup only; two actual local native blocks are still required.
// Use a period shorter than PassiveObservation's 100 ms freshness window when
// a Logic/AU measurement surface is actively checking. No polling from RT.
constexpr int stoppedAuMeasurePollingMs (bool prepared, bool idle, bool reaperMonitor,
                                          bool audioUnit, bool preparationVisible) noexcept
{
    if (prepared) return 10;
    if (audioUnit && preparationVisible) return 50;
    return idle && ! reaperMonitor ? 250 : 50;
}

// A timer restart also resets its countdown. Keep an already fast deadline
// when multiple independent message-thread owners request the same service.
constexpr bool serviceTimerNeeds50msWake (int intervalMs) noexcept
{
    return intervalMs <= 0 || intervalMs > 50;
}
}
