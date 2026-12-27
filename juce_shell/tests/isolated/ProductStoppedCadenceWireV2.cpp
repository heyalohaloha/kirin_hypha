#include "signal/ProductMeasuredStoppedPairInputV2.h"
#ifndef BASELINE
#include "signal/ProductStoppedCadenceWireV2.h"
#endif
#include <iostream>
using namespace hypha::signal_product;
using namespace controller_plan;
using U=std::uint64_t;
int main()
{
    constexpr U now=1500000000, press=now-40000000;
    const proposal::PilotBindingV2 binding{3,7,17,19,29};
    const MeasuredStoppedExpectedV2 e{binding,501,503,91,92,137,press,0};
    const auto base=[&](bool post){
        MeasuredStoppedDeliveryV2 x{binding,post?503u:501u,post?45u:15u,post?92u:91u,137,42,48000,199,2,32,2,post,{}};
        for(unsigned i=0;i<8;++i) x.window[i]={81200+i*128,1500000+i*2666667u,press+1000+i*2666667u,128};
        return x;
    };
    unsigned errors=0;
    for(unsigned c=0;c<24;++c)
    {
        auto pre=base(false), post=base(true); auto readAt=now;
        switch(c) {
            case 0: break;
            case 1: ++pre.binding.press;break;
            case 2: ++pre.prepare;break;
            case 3: ++pre.epoch;break;
            case 4: ++pre.clockDomain;break;
            case 5: ++pre.endpoint;break;
            case 6: ++pre.process;break;
            case 7: pre.post=true;break;
            case 8: pre.wrapper=1;break;
            case 9: pre.precision=64;break;
            case 10: pre.channels=1;break;
            case 11: pre.rate=44100;break;
            case 12: pre.window[0].arrivedNs=press-1;break;
            case 13: readAt+=100000000;break;
            case 14: pre.window[7].arrivedNs=now+1;break;
            case 15: pre.window[7].hostNs=pre.window[6].hostNs;break;
            case 16: pre.window[7].frames=0;break;
            case 17: pre.window[7].first+=1;break;
            case 18: ++post.stoppedPosition;break; // valid PRE delivered, but no same paired window
            case 19: ++post.epoch;break;
            case 20: case 21: case 22: case 23: break; // wire truncation, version, length and null below
        }
        std::optional<MeasuredStoppedDeliveryV2> observed;
#ifndef BASELINE
        const ExpectedCadenceDeliveryV2 wanted{e,15,199,48000,2,32};
        auto bytes=packStoppedPreCadence(pre);
        if(c==21) bytes[3]=3;
        const auto* raw=c==23?nullptr:bytes.data();
        const auto bytesRead=bytes.size()+(c==22?1u:0u)-(c==20?1u:0u);
        observed=readStoppedPreCadence(raw,bytesRead,wanted,readAt);
#endif
        // Native route is an independent fixture, not derived from wire payload.
        const StoppedNativeProof witness{binding,press+50,now+100,15,45,48000,true,true,true,true};
#ifdef BASELINE
        const auto got=reviewDeliveredMeasuredStoppedPair(StoppedPilotHost::studioWin,e,readAt,
            observed?&*observed:nullptr,&post,&witness);
#else
        const auto got=reviewExchangedStoppedCadence(StoppedPilotHost::studioWin,wanted,raw,bytesRead,readAt,&post,&witness);
#endif
        const bool wantRead=(c==0 || c==18 || c==19), wantPair=c==0;
        const bool pass=bool(observed)==wantRead
            && (got.lane==StoppedPlanLane::waitForPilot)==wantPair && !got.content;
        std::cout<<c<<'\t'<<wantRead<<'\t'<<bool(observed)<<'\t'<<wantPair<<'\t'<<unsigned(got.lane)<<'\t'<<(pass?"PASS":"FAIL")<<'\n';
        if(!pass) ++errors;
    }
    std::cerr<<"24 cadence-format cases, "<<errors<<" mismatches\n";
    return errors!=0;
}
