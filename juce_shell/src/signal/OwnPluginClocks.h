#pragma once
#include "LeakWitness.h"
#include <cstdint>
#include <cstdlib>
#include <utility>
// VST3 leaves open whether two plug-ins of one project share the count of samples a host calls
// continuous time. Cubase and Studio Pro give the process one count. Where a host counts for every
// plug-in on its own (Cakewalk Sonar, 12-25), a PRE and a POST opened with the project agree, but put
// into the running project one after the other they stay apart for good, and a stopped measurement
// that asks both for the same number never starts.
//
// Neither number is wrong, so none is corrected. Once the counts are seen to be separate, every
// Hypha of the process takes the stopped path of a host without continuous time (REAPER): the pair
// counts its own blocks, with every test of StoppedPairWindow. This only chooses that path. It
// starts nothing and is no evidence for a take.
//
// Two counts of Sonar can also stand less than a second apart: put in within that time, or both
// started over by its audio engine (12-26, a PRE and a POST added to an open project). No look at the
// numbers may call that separate, so an endpoint in Sonar or Cakewalk takes the path by that name
// (ProductEndpoint::service), and only while stopped. Studio Pro and Studio One count sample time
// for every Audio Unit on its own as well (12-27: PRE switched off and on, or put in after POST, and a
// stopped measurement stayed in preparation), so their Audio Units take it by name too.
namespace hypha::signal_product
{
// Samples between the two counts, waiting for the opt-in record. 0: nothing to write.
inline std::atomic<std::int64_t> ownPluginClocksNote {};
class OwnPluginClocks final
{
public:
    // Control thread, under the registry mutex. Of any two instances the DAW is calling right now,
    // the time between their last blocks is also the distance between the ends of those blocks on
    // one shared count. What a DAW renders ahead for one track and not for another stays well
    // below the second allowed here; a smaller distance is never read as a separate count.
    template <typename Members>
    void look (const Members& members, const WitnessBank& bank, Word now) noexcept
    {
        if (found.load() || now < nextLook) return;
        nextLook = now + lookEvery;
        LeakWitness::Clock first {};
        std::uint32_t rate {};
        std::int64_t widest {};
        for (const auto& [serial, member] : members)
        {
            const auto& h = member.identity.host;
            if (h.wrapper != 2 || h.clockSource != 1 || ! h.rate) continue;
            const auto c = bank.clock ({ member.witness, serial }, now);
            if (! c.tick) continue;
            if (! first.tick) { first = c; rate = h.rate; continue; }
            if (h.rate != rate) continue;
            const auto between = (static_cast<double> (c.tick) - static_cast<double> (first.tick)) * h.rate / 1.0e9;
            const auto apart = static_cast<std::int64_t> (c.end - first.end) - static_cast<std::int64_t> (between);
            if (std::llabs (apart) > static_cast<long long> (h.rate) && std::llabs (apart) > std::llabs (widest))
                widest = apart;
        }
        looks = widest ? looks + 1 : 0;
        if (looks < looksNeeded) return;
        ownPluginClocksNote.store (widest);
        found.store (true);
    }
    // Stays while this module is loaded: separate counts do not join again.
    bool separate() const noexcept { return found.load(); }
   #if defined (KIRIN_HYPHA_TEST_WALL_CLOCK)
    void resetForTest() noexcept { found.store (false); nextLook = 0; looks = 0; }
   #endif
private:
    static constexpr Word lookEvery = 100000000;
    static constexpr std::uint32_t looksNeeded = 3;
    std::atomic<bool> found {};
    Word nextLook {};
    std::uint32_t looks {};
};
using OwnPluginClocksRead = std::uint32_t (*) () noexcept;
#if defined (KIRIN_HYPHA_TEST_WALL_CLOCK) && ! KIRIN_HYPHA_PRE_DISPLAY
void resetOwnPluginClocksForTest() noexcept; // the process's one answer, between synthetic hosts
#endif
}
#if ! KIRIN_HYPHA_PRE_DISPLAY
// The POST module owns the one answer of the process; PRE reads it through Module. Lock-free.
extern "C" HYPHA_SIGNAL_EXPORT std::uint32_t kirin_hypha_product_own_clocks_v1() noexcept;
#endif
