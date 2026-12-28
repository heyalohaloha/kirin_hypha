#include "../../src/HyphaTimeSnapshotPresentation.h"
#include <cmath>
#include <cstdlib>
#define REQUIRE(x) do { if (! (x)) std::abort(); } while (false)
using namespace hypha::time_snapshot;
int main()
{
    Presentation p;
    KirinTimeSnapshotV2 packet {};
    packet.version=KIRIN_TIME_SNAPSHOT_VERSION; packet.struct_size=sizeof(packet);
    packet.range_start=80; packet.local_cutoff=200; packet.post_span.sample_rate=48000;
    auto& main=packet.main; main.current.target=KIRIN_TIME_POST; main.current.state=KIRIN_TIME_CURRENT_STOPPED;
    main.history_count=2; main.history_hold=1; main.current.cutoff=0;
    auto& psr=packet.psr; psr.current.target=KIRIN_TIME_DELTA; psr.current.state=KIRIN_TIME_CURRENT_STOPPED;
    psr.history_count=1; psr.history_hold=1; psr.current.cutoff=120;
    KirinTimeHistoryEntryV2 first {}, last {};
    first.first_observed=110; first.last_observed=120;
    last=first; last.first_observed=175; last.last_observed=180;
    first.total_count=last.total_count=1;
    for (unsigned i=0;i<3;++i) { first.valid_count[i]=last.valid_count[i]=1; first.ranges[i].mean=-28+int(i); last.ranges[i].mean=-18+int(i); }
    REQUIRE(p.apply(packet,{first,last},{first},10,10,true));
    REQUIRE(p.historyCutoff(p.main())==200 && p.historyCutoff(p.psr())==120);
    REQUIRE(connects(first,last,0)==false); // the fixture did not attest continuity
    REQUIRE(p.heldMainValue(Metric::momentary)==-18 && p.heldMainValue(Metric::shortTerm)==-17 && p.heldMainValue(Metric::truePeak)==-16);
    REQUIRE(!p.main().currentAvailable(Metric::momentary) && std::isnan(p.main().value(Metric::momentary)));
    last.valid_count[1]=0; REQUIRE(p.apply(packet,{first,last},{first},20,20,true));
    REQUIRE(std::isnan(p.heldMainValue(Metric::shortTerm))); // no substituted older value
    p.selectMainTarget(KIRIN_TIME_DELTA); REQUIRE(std::isnan(p.heldMainValue(Metric::momentary)));
    main.current.target=KIRIN_TIME_DELTA; REQUIRE(p.apply(packet,{first,last},{first},30,30,true));
    REQUIRE(p.historyCutoff(p.main())==0 && std::isnan(p.heldMainValue(Metric::momentary)));
    main.current.target=KIRIN_TIME_POST; main.current.state=KIRIN_TIME_CURRENT_LIVE;
    main.current.remaining_ms=350; main.current.completion_age_ms=10; main.current.cutoff=250;
    main.current.finite_mask=1; main.current.values[0]=-4.0;
    packet.local_cutoff=250;
    REQUIRE(p.apply(packet,{first,last},{first},40,40,true));
    REQUIRE(p.main().currentAvailable(Metric::momentary) && p.main().value(Metric::momentary)==-4.0);
    REQUIRE(std::isnan(p.heldMainValue(Metric::momentary)));
}
