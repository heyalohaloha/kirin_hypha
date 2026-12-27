#ifdef BASELINE
#include "signal/ProductMeasuredStoppedPairInputV2.h"
#else
#include "signal/ProductStoppedPilotFencedReviewV2.h"
#endif
#include <iostream>
using namespace hypha::signal_product;
using namespace controller_plan;
#ifdef BASELINE
enum class StoppedQuietResultV2 : std::uint8_t { unobserved, quiet, sounded, unknown };
struct IndependentStoppedPilotSpanV2 {proposal::PilotBindingV2 binding;std::uint64_t observer, clockDomain,start,end,observedAt;StoppedQuietResultV2 result;};
struct PostStoppedPilotFenceV2 {proposal::PilotBindingV2 binding;std::uint64_t postEndpoint,prepare,clockDomain,captureId,start,end,observedAt;bool clearedBeforeFirstWrite,uninterrupted;};
#endif
using U=std::uint64_t;
using H=StoppedPilotHost;
using L=StoppedPlanLane;
int main()
{
    constexpr U now=1500000000, press=now-40000000, origin=81200, captureBegin=150000;
    constexpr unsigned fragment=512, span=2048, off=521, rate=48000, captureId=63;
    const proposal::PilotBindingV2 binding{3,7,17,19,29};
    const MeasuredStoppedExpectedV2 route{binding,501,503,91,92,137,press,captureId
#ifndef OLD_OBSERVER
        ,505
#endif
    };
    const StoppedNativeProof witness{binding,press+50,now+100,15,45,rate,true,true,true,true};
    const auto delivery=[&](bool post){
        MeasuredStoppedDeliveryV2 x{binding,post?503u:501u,post?45u:15u,post?92u:91u,137,42,rate,199,2,32,2,post,{}};
        for(unsigned i=0;i<8;++i) x.window[i]={origin+i*128,1500000+i*2666667u,press+1000+i*2666667u,128};
        return x;
    };
    const auto pre=delivery(false), post=delivery(true);
    std::array<float,fragment> waveform{};
    std::array<float,span*2> returned{};
    for(unsigned i=0;i<fragment;++i)
    {
        waveform[i]=static_cast<float>(int((i*i+17*i)%73)-36)/90000.f;
        returned[(off+i)*2]=returned[(off+i)*2+1]=waveform[i];
    }
    const proposal::AuthorizedCaptureV2 owner{binding,captureBegin,captureBegin+span,fragment,rate,2,true,true,false};
    const proposal::PilotCaptureBlockV2 block{binding,captureBegin,span,rate,true,true,false};
    const StoppedPilotSearchV2 search{binding,captureId,captureBegin,captureBegin+span-1,captureBegin+off,captureBegin+off,true,true};
    unsigned errors=0;
    for(unsigned c=0;c<27;++c)
    {
        IndependentStoppedPilotSpanV2 quiet{binding,505,137,captureBegin,captureBegin+span,now-30,StoppedQuietResultV2::quiet};
        PostStoppedPilotFenceV2 fence{binding,503,45,137,captureId,captureBegin,captureBegin+span,now-20,true,true};
        StoppedPilotCaptureViewV2 data{&owner,&block,1,captureId,{waveform.data(),fragment,returned.data(),span,now-100,15,45},&search};
        auto e=route;
        const auto* q=&quiet; const auto* z=&fence;
        switch(c) {
            case 0: break;
            case 1: q=nullptr;break;
            case 2: z=nullptr;break;
            case 3: quiet.observer=501;break;
            case 4: quiet.observer=503;break;
            case 5: quiet.result=StoppedQuietResultV2::sounded;break;
            case 6: quiet.result=StoppedQuietResultV2::unknown;break;
            case 7: ++quiet.start;break;
            case 8: --quiet.end;break;
            case 9: ++quiet.clockDomain;break;
            case 10: ++quiet.binding.press;break;
            case 11: quiet.observedAt=now-110;break;
            case 12: fence.clearedBeforeFirstWrite=false;break;
            case 13: fence.uninterrupted=false;break;
            case 14: ++fence.captureId;break;
            case 15: ++fence.binding.route;break;
            case 16: ++fence.prepare;break;
            case 17: --fence.end;break;
            case 18: ++fence.clockDomain;break;
            case 19: fence.observedAt=now+10;break;
            case 20: data.samples.exactPre=nullptr;break;
            case 21: data.samples.post=nullptr;break;
            case 22: data.currentSearch=nullptr;break;
            case 23: ++data.retainedCaptureId;break;
            case 24: quiet.observer=506;break; // different current monitor is not this route's witness
            case 25:
#ifndef OLD_OBSERVER
                e.independentObserver=0;
#endif
                break;
            case 26:
#ifndef OLD_OBSERVER
                e.independentObserver=e.orderedPre;
#endif
                break;
        }
#ifdef BASELINE
        (void)q;(void)z;
        const auto got=reviewDeliveredMeasuredStoppedPair(H::studioWin,e,now,&pre,&post,&witness,data);
#else
        const auto got=reviewFencedStoppedPilot(H::studioWin,e,now,&pre,&post,&witness,q,z,data);
#endif
        const auto want=c==0?L::contentPlanV2:L::waitForPilot;
        const bool pass=got.lane==want && (c==0 ? got.content && got.content->receivedOrigin==captureBegin+off : !got.content);
        std::cout<<c<<'\t'<<unsigned(want)<<'\t'<<unsigned(got.lane)<<'\t'<<(pass?"PASS":"FAIL")<<'\n';
        if(!pass) ++errors;
    }
    std::cerr<<"27 fenced-receipt cases, "<<errors<<" mismatches\n";
    return errors!=0;
}
