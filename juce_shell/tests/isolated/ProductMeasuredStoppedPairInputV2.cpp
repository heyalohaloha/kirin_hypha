#ifdef BASELINE
#include "signal/MeasuredStoppedCadenceProducerV2.h"
#include "signal/ProductMeasuredStoppedPlanV2.h"
#else
#include "signal/ProductMeasuredStoppedPairInputV2.h"
#endif
#include <iostream>
#include <cstdlib>
using namespace hypha::signal_product;
using namespace controller_plan;
using U = std::uint64_t;
using H = StoppedPilotHost;
using M = proposal::MacPilotLaneV2;
using L = StoppedPlanLane;

#ifdef BASELINE
// Build the contiguous native sides the current reviewer can see. It has
// only the latest publication time, not the arrival time of each block.
struct MeasuredStoppedDeliveryV2
{
    proposal::PilotBindingV2 binding {};
    U endpoint {}, prepare {}, epoch {}, clockDomain {}, stoppedPosition {};
    std::uint32_t rate {}, process {};
    std::uint8_t channels {}, precision {}, wrapper {};
    bool post {};
    MeasuredStoppedCadenceProducerV2::Window window {};
};
struct MeasuredStoppedExpectedV2
{
    proposal::PilotBindingV2 binding {};
    U orderedPre {}, orderedPost {}, preEpoch {}, postEpoch {}, clockDomain {}, pressedAt {}, retainedCaptureId {};
};
static StoppedPlanDecision reviewDeliveredMeasuredStoppedPair (H host, const MeasuredStoppedExpectedV2& e,
    U now, const MeasuredStoppedDeliveryV2* a, const MeasuredStoppedDeliveryV2* z,
    const StoppedNativeProof* n, const StoppedPilotCaptureViewV2& data, const proposal::MacPilotInstalledRouteV2* mac)
{
    const auto pack=[](const auto& from) {
        MeasuredStoppedSideV2 out{from.binding,from.endpoint,from.prepare,from.epoch,from.clockDomain,
            from.stoppedPosition,from.window.back().arrivedNs,from.rate,from.process,from.channels,
            from.precision,from.wrapper,from.window.size(),from.post,{}};
        for (std::size_t i=0;i<from.window.size();++i)
            out.blocks[i]={from.window[i].first,from.window[i].hostNs,from.window[i].frames,true,true,true,true};
        return out;
    };
    if (!a || !z) return {L::waitForNative,{}};
    auto pre=pack(*a), post=pack(*z);
    return reviewMeasuredStoppedPilot(host,false,e.binding,now,n,
        {&pre,&post,e.orderedPre,e.orderedPost,e.clockDomain,e.preEpoch,e.postEpoch,e.retainedCaptureId,e.pressedAt},
         data,mac);
}
#endif

int main()
{
    constexpr U start=1000000000, now=start+50000000, delta=2666667;
    constexpr auto rate=48000u, frames=128u;
    constexpr proposal::PilotBindingV2 binding{3,7,17,19,29};
    const auto side=[&](bool post){
        MeasuredStoppedDeliveryV2 x{binding,post?503u:501u,post?45u:15u,post?92u:91u,137,42,rate,199,2,32,2,post,{}};
        MeasuredStoppedCadenceProducerV2 producer;
        for (unsigned i=0;i<8;++i)
            producer.record({81200+i*frames,1500000+i*delta,start+500+i*delta+(post?10:0),frames},true,i!=0);
        if (!producer.copyUnderPassiveRevision(now,x.window)) std::abort();
        return x;
    };
    const struct {H host; M lane;} cases[]{{H::studioMac,M::studioVst3},{H::cubaseMac,M::cubaseVst3},
        {H::studioWin,M::unknown},{H::cubaseWin,M::unknown},{H::sonarWin,M::unknown}};
    int failures=0, total=0;
    for (const auto c:cases)
    {
        const proposal::MacPilotInstalledRouteV2 m{c.lane,2,true,true,true,true,true};
        const auto* mac=c.lane==M::unknown?nullptr:&m;
        for (unsigned i=0;i<20;++i)
        {
            auto a=side(false), z=side(true);
            MeasuredStoppedExpectedV2 e{binding,501,503,91,92,137,start,0};
            StoppedNativeProof n{binding,start+100,now+100,15,45,rate,true,true,true,true};
            const auto* ap=&a; const auto* zp=&z; const auto* np=&n;
            auto expect=L::waitForNative;
            switch(i)
            {
                case 0: expect=L::waitForPilot;break;
                case 1: ap=nullptr;break;
                case 2: zp=nullptr;break;
                case 3: z.binding.press-=1;break;
                case 4: z.clockDomain+=1;break;
                case 5: z.prepare+=1;break;
                case 6: z.epoch+=1;break;
                case 7: z.stoppedPosition+=1;break;
                case 8: z.window[4].first+=1;break;
                case 9: z.window[4].hostNs+=1000000;break;
                case 10: z.window[4].frames-=1;break;
                case 11: a.window[0].arrivedNs=start-1;break;
                case 12: z.window[3].arrivedNs=z.window[2].arrivedNs;break;
                case 13: z.window[7].arrivedNs=now+1;break;
                case 14: n.independentlyQuiet=false;break;
                case 15: n.knownStopped=false;break;
                case 16: z.post=false;break;
                case 17: np=nullptr;break;
                case 18: z.window={};break;
                case 19: z.process+=1;break;
            }
            const auto got=reviewDeliveredMeasuredStoppedPair(c.host,e,now,ap,zp,np,{},mac);
            std::cout << unsigned(c.host) << '\t' << i << '\t' << unsigned(expect) << '\t' << unsigned(got.lane)
                      << '\t' << (expect==got.lane&&!got.content?"PASS":"FAIL") << '\n';
            ++total; if (expect!=got.lane || got.content) ++failures;
        }
    }
    std::cerr << total << " pair DTO cases; " << failures << " mismatches\n";
    return failures!=0;
}
