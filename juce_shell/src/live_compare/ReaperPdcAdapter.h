#pragma once
#include "ReaperPdcMailbox.h"
#include "ReaperTransportWitness.h"
#include "ReaperChainStatus.h"
#include "ReaperCandidateNames.h"
#include "ReaperAutomaticPairTrack.h"
#include <memory>
namespace Steinberg { class FUnknown; }

namespace hypha::live_compare
{
// Owns host interfaces only on the non-RT side. The wrapper hook retains/releases context;
// the existing processor message-thread timer reads the public REAPER APIs.
class ReaperPdcAdapter
{
public:
    ReaperPdcAdapter();
    ~ReaperPdcAdapter();
    void setHost (Steinberg::FUnknown*);
    void prepare (bool enabled) noexcept { active.store (enabled); mailbox.invalidate(); transportWitness.invalidate(); }
    // The PDC token ends here. REAPER's play state is asked anew in every block and is as
    // true in a bypass: without it a stopped REAPER could count as playing.
    void invalidateForBypass() noexcept { mailbox.invalidate(); }
    // Audio thread, every block: REAPER is asked now. watch keeps the binding serviced
    // (serviceTransport() is true while that needs the 50 ms timer).
    ReaperTransport transport (bool watch, const void** project = nullptr) noexcept
    {
        if (watch) transportWanted.store (true, std::memory_order_relaxed);
        return transportWitness.read (project);
    }
    bool serviceTransport(); // message thread
    bool needsService() const noexcept { return active.load(); }
    bool monitoring() const noexcept { return inspecting; } // message thread only
    ReaperChainRestriction restriction() const noexcept { return limitation.load(); }
    bool readStoppedDevice (std::uint32_t rate, std::uint32_t& frames, std::uint64_t& identity,
                            std::uint8_t& route, std::uint64_t& topology) const;
    // Route 1 only: is this FX's track the one way out for the chosen PRE's sound (ReaperSoleWayOut.h)?
    bool soleWayOut (const juce::String& preId, std::uint64_t topology, std::uint64_t preparation, std::uint64_t pair) const; // message thread
    void service (bool interested, bool returnOnly = false);
    std::uint64_t currentW5Control (std::uint64_t now) const noexcept
    { return active.load (std::memory_order_acquire) ? mailbox.currentW5Control (now) : 0; }
    std::vector<ReaperCandidateName> candidateNames() const; // explicit menu read, including stopped transport
    AutomaticPairTrack automaticPairTrackFor (const juce::String& instanceId) const;
    void observe (BlockClock& block, double rate, bool usable) noexcept
    { if (active.load (std::memory_order_relaxed)) mailbox.observe (block, rate, usable); }
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    std::atomic<bool> active { false };
    ReaperPdcMailbox mailbox;
    ReaperTransportWitness transportWitness;
    std::atomic<bool> transportWanted { false };
    bool inspecting = false;
    std::atomic<ReaperChainRestriction> limitation { ReaperChainRestriction::none };
};
}
