#pragma once
#include "HyphaNamedComparisonEvidence.h"
namespace hypha::observatory
{
// The live PRE / POST compare as the footer shows it (INV-LC4). PRE can be selected while POST
// still sounds, until the correspondence at this position is proven: the PRE control says WAIT.
// Which side the LISTEN / A/B line says is sounding (none: the line is not shown).
enum class HeardSide : unsigned char { none, pre, post, preChosen, postChosen, postWhileWaiting };

struct LiveCompareFooter
{
    HeardSide heard = HeardSide::none;
    bool entryEnabled = false; // this POST can open a session (host format, platform, layout)
    bool entrySupported = false; // this POST offers LISTEN and A/B at all (INV-LC9); greyed when not enabled
    const char* entryRefusal = ""; // why LISTEN and A/B cannot open now
    const char* blindRefusal = ""; // why BLIND cannot open now
    bool active = false, candidate = false;
    bool finishing = false, blindAvailable = false;
    bool preSelected = false;
    bool preWaiting = false;
    bool matched = false, matchHeld = false; // fixed gain exists; held needs reconfirmation
    bool matchLimited = false; // that MATCH stopped at the true-peak ceiling: PRE is still quieter
    bool matchOff = false;     // MATCH turned off in this LISTEN; a press turns the same MATCH on
    int preGainTenthsDb = 0;   // that gain in 0.1 dB steps, as the PRE control shows it
    int postHeldTenthsDb = 0;  // approved POST attenuation (0 or below), held until RETURN
    bool contentHeld = false;  // INV-LC10: a content timing notice; PRE still sounds at K
    bool following = false;    // INV-LC16: AUTO keeps PRE's gain on POST's loudness
    bool compensationOff = false; // INV-LC8: the host's delay compensation is off; PRE waits
    const char* recoveryHelp = "";
    live_compare_ui::NamedComparisonEvidence matchEvidence = live_compare_ui::NamedComparisonEvidence::none;
    constexpr const char* heldMatchHelp() const noexcept
    {
        return matchHeld && ! matchOff && ! following && ! matchLimited
            ? "Previous MATCH retained; current passage not yet confirmed. Use MENU to run MATCH again."
            : nullptr;
    }
    bool operator== (const LiveCompareFooter& other) const noexcept
    {
        return heard == other.heard && candidate == other.candidate && finishing == other.finishing && blindAvailable == other.blindAvailable
            && entryEnabled == other.entryEnabled && entrySupported == other.entrySupported
            && entryRefusal == other.entryRefusal && blindRefusal == other.blindRefusal && active == other.active
            && preSelected == other.preSelected && preWaiting == other.preWaiting
            && matched == other.matched && matchHeld == other.matchHeld && matchLimited == other.matchLimited
            && matchOff == other.matchOff && matchEvidence == other.matchEvidence
            && preGainTenthsDb == other.preGainTenthsDb && postHeldTenthsDb == other.postHeldTenthsDb
            && contentHeld == other.contentHeld && following == other.following
            && compensationOff == other.compensationOff && recoveryHelp == other.recoveryHelp;
    }
};

}
#include "HyphaLiveNowRow.h"
