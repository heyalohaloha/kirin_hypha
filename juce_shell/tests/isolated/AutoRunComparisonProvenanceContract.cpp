#include "../../src/measure/AutoRunComparisonProvenance.h"
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace hypha::measure_face::auto_comparison;
using A = Availability;
static void check (bool ok, const char* why)
{
    if (! ok) { std::cerr << why << '\n'; std::exit (1); }
}
static Observation row (std::uint64_t ordinal, std::uint64_t take,
                        double hz, std::optional<double> value, Unit unit = Unit::dB)
{
    return {{11,0,3,"stereo",Category::amplitude,unit,hz,-12.,48000,0},ordinal,take,value};
}
static ReadOnlyRun live (std::uint64_t run, std::vector<Observation> values)
{
    return {{run,{"Fixture Host","VST3",48000,480,0},true,std::move (values)},
            {Source::ordinaryObserved,7,run,false,false,{}}};
}
int main()
{
    const auto a = live (100, {row(1,11,500.,0.),row(2,12,1000.,-1.)});
    const auto b = live (200, {row(1,21,500.,0.),row(2,22,1000.,2.)});
    const auto clean = compareReadOnly (a,b);
    check (clean.availability == A::ready && clean.display.rows.size() == 2, "independent proved current AUTO pair");
    check (clean.display.rows.front().delta == 0. && clean.display.rows.back().delta == 3.,
        "equal real observations can be zero; second is a true difference");

    auto continued = b;
    continued.values.id = continued.origin.logicalRun = 100; // accepted same editor scope after Resume
    check (compareReadOnly (a,continued).availability == A::sameLineage, "same list, later seal is not a second A/B");
    continued.origin.logicalRun = 999;
    check (compareReadOnly (a,continued).display.rows.empty(), "ordinary scope cannot rename the observed list");

    auto copiedPrefix = b;
    copiedPrefix.values.ordinary.front().take = 11;
    const auto tail = compareReadOnly (a,copiedPrefix);
    check (tail.availability == A::ready && tail.display.rows.size() == 1 && tail.display.rows.front().key.hz == 1000.,
        "repeated earlier take does not count; distinct matching new tail does");
    copiedPrefix.values.ordinary.back().take = 12;
    check (compareReadOnly (a,copiedPrefix).availability == A::noIndependentRows, "only copied values is not a comparison");

    auto dup = b;
    dup.values.ordinary[1].take = dup.values.ordinary[0].take; // different planned point but same proof
    check (compareReadOnly (a,dup).display.rows.empty(), "same take inside one result is not two real points");
    dup = b;
    dup.values.ordinary[1].ordinal = dup.values.ordinary[0].ordinal;
    check (compareReadOnly (a,dup).display.rows.empty(), "duplicated item ordinal under separate labels");
    dup = b;
    dup.values.ordinary[1].take = 11; // an A-side prior take even under a different key
    check (compareReadOnly (a,dup).display.rows.empty(), "shared proof cannot be relabelled as independent");
    dup = b;
    dup.values.ordinary[0].key.unit = Unit::dBc;
    dup.values.ordinary[1].value = std::nullopt;
    check (compareReadOnly (a,dup).display.rows.empty(), "different units and a missing value do not become zero");
    dup = b;
    dup.values.ordinary[0].value.reset();
    dup.values.ordinary[1].value = std::numeric_limits<double>::quiet_NaN();
    check (compareReadOnly (a,dup).availability == A::noIndependentRows, "lost/invalid values are not a match");
    dup = b; dup.values.completed = false;
    check (compareReadOnly (a,dup).availability == A::noIndependentRows, "prepared or interrupted isn't a complete B");

    auto old = b;
    old.origin.source = Source::previousExplicitRead;
    check (compareReadOnly (a,old).availability == A::previousReadOnly, "open request or filename only is not proof");
    old.origin.readerVerified = true;
    old.origin.completeEpisodes = true;
    old.origin.episodes = {{201,2},{202,3}};
    check (compareReadOnly (a,old).availability == A::previousReadOnly, "mixed side lacking episode identity stays view-only");
    auto observed = a;
    observed.origin.completeEpisodes = true;
    observed.origin.episodes = {{101,1}};
    check (compareReadOnly (observed,old).availability == A::ready, "typed independent complete inputs are eligible in this fixture only");
    old.origin.episodes.push_back ({101,1});
    check (compareReadOnly (observed,old).availability == A::sameLineage, "resumed path includes the other file's episode");
    old.origin.episodes = {{201,2},{202,3}};
    old.origin.logicalRun = observed.origin.logicalRun;
    check (compareReadOnly (observed,old).availability == A::sameLineage, "serialized terminal alias shares the logical root");
    old.origin.logicalRun = 200;
    ++old.origin.domain;
    check (compareReadOnly (observed,old).availability == A::previousReadOnly, "uncombined receipt domains are not comparable");
    old.origin.domain = observed.origin.domain;
    old.origin.episodes = {{201,2},{201,2}};
    check (compareReadOnly (observed,old).availability == A::previousReadOnly, "duplicate episode metadata is not complete proof");
    old.origin.episodes = {{201,2}};
    old.values.ordinary[0].take = 11;
    check (compareReadOnly (observed,old).display.rows.size() == 1, "complete archive still cannot supply a replayed point");
    check (a.values.ordinary[0].value == 0. && b.values.ordinary[0].take == 21,
        "ordinary read-only comparison never modifies inputs");
    std::cout << "N1648 same logical resume, typed read-only archive and independent per-item receipts\n";
}
