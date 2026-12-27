#pragma once

namespace hypha::record_ui
{
inline constexpr auto wavWaiting = "Measurements saved; waiting for Kirin OS audio (auto link)";
// Drawn in its place where the whole sentence does not fit one line; help and accessibility keep the sentence.
inline constexpr auto wavWaitingShort = "Audio pending";

// The native snapshot may be briefly busy. A prior positive is not an
// unlimited promise: expire it without inventing a receipt or blocking IO.
class WavNoticeFreshness
{
public:
    bool observe (double now, bool recordActive, bool snapshotKnown, bool pending) noexcept
    {
        if (recordActive || (snapshotKnown && ! pending) || !(now >= 0.0))
            lastPending = -1.0;
        else if (snapshotKnown && pending)
            lastPending = now;
        else if (now < lastPending || now - lastPending > maximumBusyHoldSeconds)
            lastPending = -1.0;
        return lastPending >= 0.0;
    }
private:
    static constexpr double maximumBusyHoldSeconds = 0.5;
    double lastPending = -1.0;
};
}
