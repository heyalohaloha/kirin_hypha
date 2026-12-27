#include "signal/ProductMeasuredStoppedPlanV2.h"
#include <iostream>
using namespace hypha::signal_product;
using namespace controller_plan;
using U=std::uint64_t;
using H=StoppedPilotHost;
using M=proposal::MacPilotLaneV2;
using L=StoppedPlanLane;
int main()
{
    const proposal::PilotBindingV2 binding{3,7,17,19,29};
    constexpr U now=1000000000;
    const StoppedNativeProof witness{binding,now-1000,now+1000,15,45,48000,true,true,true,true};
    const auto side=[&](bool post) {
        MeasuredStoppedSideV2 x {binding,post?503u:501u,post?45u:15u,91u,137u,42u,now-10,
            48000u,199u,2u,32u,2u,measuredStoppedBlocks,post,{}};
        for(unsigned i=0;i<8;++i) x.blocks[i]={81200+i*128,1500000+i*2666667ull,128,true,true,true,true};
        return x;
    };
    auto pre=side(false), post=side(true);
    const MeasuredStoppedPairV2 geometry{&pre,&post,501,503,137,91,91,0,now-1100};
    unsigned total=0, failures=0;
    for (auto h:{H::studioMac,H::cubaseMac}) for(unsigned i=0;i<8;++i)
    {
        proposal::MacPilotInstalledRouteV2 mac{h==H::studioMac?M::studioVst3:M::cubaseVst3,2,true,true,true,true,true};
        auto n=witness;
        L expected=L::waitForNative;
        switch (i) {
            case 0: expected=L::waitForPilot;break;
            case 1: mac.wrapper=1;break;
            case 2: mac.sameProcess=false;break;
            case 3: mac.nativeLoadObserved=false;break;
            case 4: mac.nativeMonitoredRoute=false;break;
            case 5: mac.nativeTransportStopped=false;break;
            case 6: mac.noHelper=false;break;
            case 7: n.independentlyQuiet=false;break;
        }
        const auto got=reviewMeasuredStoppedPilot(h,false,binding,now,&n,geometry,{},&mac);
        std::cout<<unsigned(h)<<'\t'<<i<<'\t'<<unsigned(expected)<<'\t'<<unsigned(got.lane)
            <<'\t'<<(expected==got.lane&&!got.content?"PASS":"FAIL")<<'\n';
        ++total;if(expected!=got.lane||got.content)++failures;
    }
    std::cerr<<total<<" prerequisites; "<<failures<<" mismatches\n";
    return failures!=0;
}
