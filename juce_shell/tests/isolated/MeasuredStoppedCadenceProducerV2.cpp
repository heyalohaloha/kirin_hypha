#include "signal/MeasuredStoppedCadenceProducerV2.h"
#include "signal/ProductMeasuredStoppedPlanV2.h"
#include <iostream>

using C=hypha::signal_product::MeasuredStoppedCadenceProducerV2;
int main()
{
    unsigned n=0,bad=0;
    for(unsigned setting=0;setting<24;++setting)
    {
        C c;
        constexpr std::uint64_t first=100, frameNs=10666667;
        for(unsigned i=0;i<8;++i)
        {
            C::NativeBlock b{first+i*512,1000+i*frameNs,2000+i*frameNs,512};
            bool valid=true, continuous=i>0;
            if(i==7)
            {
                if(setting==1) valid=false; // e.g. play, record or bypass
                if(setting==2) b.hostNs=0; // host doesn't supply actual native timing
                if(setting==3) b.frames=1024;
                if(setting==4) continuous=false; // same-process identity/epoch or seek changed
                if(setting==5) b.first++;
                if(setting==6) b.hostNs-=frameNs;
                if(setting==7) b.arrivedNs-=frameNs;
            }
            if (setting>=10 && setting<=16 && i==setting-9) valid=false;
            if (setting==8 && i==7) break;
            if (setting==9) b.hostNs=0;
            if (setting==17 && i==6) b.frames=64;
            if ((setting==18 || setting==19) && i==7) b.first = UINT64_MAX-4;
            if (setting==20 && i==7) b.arrivedNs=0;
            c.record(b,valid,continuous);
        }
        C::Window w{};
        const auto now=2001+7*frameNs+(setting==21?100000000:0)-(setting==22?2:0);
        const bool expected=setting==0 || setting==23;
        const bool ok=c.copyUnderPassiveRevision(now,w);
        if(ok!=expected || (ok && (w.front().first!=first || w.back().first!=first+7*512)))++bad;
        ++n;
    }
    {
        C c;
        for(unsigned i=0;i<11;++i)c.record({30+i*256,30000+i*13,60000+i*24,256},true,i!=0);
        C::Window w{};
        if(!c.copyUnderPassiveRevision(60300,w)||w.front().first!=30+3*256||w.back().first!=30+10*256)++bad;
        ++n;
    }
    using namespace hypha::signal_product;
    using namespace controller_plan;
    using H=StoppedPilotHost;
    using M=proposal::MacPilotLaneV2;
    using L=StoppedPlanLane;
    for(const auto host:{H::studioWin,H::cubaseWin,H::sonarWin}) {
        if(reviewMeasuredStoppedPilot(host,false,{},17,nullptr,{}).lane!=L::waitForNative)++bad;
        ++n;
    }
    for(const auto host:{H::studioMac,H::cubaseMac}) {
        proposal::MacPilotInstalledRouteV2 scope {};
        scope.lane=host==H::studioMac?M::studioVst3:M::cubaseVst3; // no other fact
        if(reviewMeasuredStoppedPilot(host,false,{},17,nullptr,{}, {}, &scope).lane!=L::waitForNative)++bad;
        ++n;
    }
    std::cout<<n<<" isolated cases (25 native cadence producer, 5 local-only entry), "<<bad<<" mismatches\n";
    return bad!=0;
}
