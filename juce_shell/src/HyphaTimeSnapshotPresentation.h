#pragma once

#include "kirin_hypha_time_snapshot_ffi.h"

#include <cstdint>
#include <vector>

namespace hypha::time_snapshot
{
enum class Metric : unsigned { momentary, shortTerm, truePeak, psr, plr, correlation };

struct Component
{
    KirinTimeComponentV2 facts {};
    std::vector<KirinTimeHistoryEntryV2> history;
    double deadlineMs = 0.0;
    std::uint8_t hostCycle = 0; // 0 unknown, 1 cycle, 2 linear; wording only

    bool currentAvailable (Metric) const noexcept;
    double value (Metric) const noexcept;
};

// An accepted packet owns both components. The current scalar is never
// reconstructed from history. No acquisition occurs in this presentation.
class Presentation
{
public:
    bool apply (const KirinTimeSnapshotV2&,
                std::vector<KirinTimeHistoryEntryV2> mainHistory,
                std::vector<KirinTimeHistoryEntryV2> psrHistory,
                double pollStartedMs, double nowMs, bool showPsr);
    bool advance (double nowMs) noexcept;
    void setHostCycle (std::uint8_t cycle) noexcept { mainComponent.hostCycle = psrComponent.hostCycle = cycle; }
    bool observeInput (bool active) noexcept;
    void selectMainTarget (std::uint8_t target) noexcept;
    void retire (bool localSourceChanged) noexcept;

    bool available() const noexcept { return havePacket; }
    bool psrVisible() const noexcept { return showPsrLane; }
    const KirinTimeSnapshotV2& packet() const noexcept { return accepted; }
    const Component& main() const noexcept { return mainComponent; }
    const Component& psr() const noexcept { return psrComponent; }
    std::uint64_t revision() const noexcept { return presentationRevision; }
    double normalizedX (std::uint64_t observed) const noexcept;
    std::uint64_t historyCutoff (const Component&) const noexcept;
    double heldMainValue (Metric) const noexcept; // explicitly historical legend, not currentAvailable

private:
    KirinTimeSnapshotV2 accepted {};
    Component mainComponent, psrComponent;
    std::uint64_t presentationRevision = 0;
    bool havePacket = false, showPsrLane = false;
    bool knownInactive = false, haveStopFence = false;
    KirinTimeSourceSpanV2 stoppedSource {};
    std::uint64_t stoppedCutoff = 0;
};

bool sameSpan (const KirinTimeSourceSpanV2&, const KirinTimeSourceSpanV2&) noexcept;
bool connects (const KirinTimeHistoryEntryV2& previous,
               const KirinTimeHistoryEntryV2& current, unsigned rangeIndex) noexcept;
unsigned rangeIndex (Metric) noexcept;

// A playing cycle proves the two clocks at its next wrap; a linear timeline needs a new start.
inline const char* clockUnverifiedText (std::uint8_t hostCycle) noexcept
{
    return hostCycle == 1 ? "Clocks not matched yet. Compared from next lap"
         : hostCycle == 2 ? "Clocks not matched yet. Stop and play again"
         : "Clocks not matched. Next lap or replay compares";
}
}
