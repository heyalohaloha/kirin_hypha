#include "signal/ProductMeasuredStoppedPlanV2.h"
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace hypha::signal_product;
using namespace controller_plan;
using U = std::uint64_t;
using H = StoppedPilotHost;
using M = proposal::MacPilotLaneV2;
using L = StoppedPlanLane;

int main()
{
    constexpr U now=94000000, pressTime=90000000, clock=137, captureId=53, pos=18031;
    constexpr unsigned rate=48000, frames=512, pcmFrames=4096, count=8, offset=521, wave=1024;
    const proposal::PilotBindingV2 binding{3,7,17,19,29};
    const decltype(binding) prior{3,6,17,19,29};
    std::array<float,wave> material{};
    std::array<float,pcmFrames*2> post{};
    for (unsigned i=0;i<wave;++i)
    {
        // Synthetic samples only, never emitted.
        material[i] = static_cast<float>(int((i*i+17*i)%73)-36)/90000.f;
        post[(offset+i)*2] = post[(offset+i)*2+1] = material[i];
    }
    std::array<proposal::PilotCaptureBlockV2,pcmFrames/frames> spans{};
    for(unsigned i=0;i<spans.size();++i) spans[i]={binding,pos+i*frames,frames,rate,true,true,false};
    const proposal::AuthorizedCaptureV2 grant{binding,pos,pos+pcmFrames,wave,rate,2,true,true,false};
    const StoppedPilotSearchV2 search{binding,captureId,pos,pos+pcmFrames-1,pos+offset,pos+offset,true,true};
    const StoppedPilotCaptureViewV2 captured{&grant,spans.data(),spans.size(),captureId,
        {material.data(),wave,post.data(),pcmFrames,now-1000,15,45},&search};
    const StoppedNativeProof witness{binding,pressTime+1000,now+10000,15,45,rate,true,true,true,true};
    const auto side=[&](bool postSide) {
        MeasuredStoppedSideV2 out{};
        out.binding=binding; out.endpoint=postSide?503:501; out.prepare=postSide?45:15;
        out.clockEpoch=91;out.clockDomain=clock;out.stoppedPosition=42;out.publishedAt=now-21;
        out.rate=rate;out.process=199;out.channels=2;out.precision=32;out.wrapper=2;
        out.count=count;out.post=postSide;
        constexpr U blockNs=10666667;
        for(unsigned i=0;i<count;++i) out.blocks[i]={81201+i*frames,1500000+i*blockNs,frames,true,true,true,true};
        return out;
    };
    int tests=0, failures=0;
    const auto check=[&](StoppedPlanDecision d,L lane) {
        ++tests;
        if(d.lane != lane || (lane==L::contentPlanV2 && (! d.content || d.content->receivedOrigin != pos+offset))
            || (lane!=L::contentPlanV2 && d.content)) ++failures;
    };
    struct Route {H host; M mac;};
    const Route routes[]={{H::studioMac,M::studioVst3},{H::cubaseMac,M::cubaseVst3},
        {H::studioWin,M::unknown},{H::cubaseWin,M::unknown},{H::sonarWin,M::unknown}};
    for(auto option:routes)
    {
        const proposal::MacPilotInstalledRouteV2 route{option.mac,2,true,true,true,true,true};
        const auto* mac=option.mac==M::unknown?nullptr:&route;
        for(unsigned mode=0;mode!=36;++mode)
        {
            auto a=side(false), z=side(true); auto n=witness; auto c=captured;
            auto adjusted=grant; auto found=search; auto changed=spans;
            MeasuredStoppedPairV2 p{&a,&z,501,503,clock,91,91,captureId,pressTime};
            auto expected=L::waitForNative;
            switch(mode)
            {
                case 0: expected=L::contentPlanV2; break;
                case 1: p.pre=nullptr;break;
                case 2: p.post=nullptr;break;
                case 3: z.blocks[7].frames=511;break;
                case 4: z.blocks[3].firstRender+=1;break;
                case 5: z.blocks[6].systemTimeNs+=500000;break;
                case 6: z.blocks[0].systemTimeNs=0;break;
                case 7: z.blocks[2].realtime=false;break;
                case 8: a.blocks[5].transportStopped=false;break;
                case 9: a.blocks[3].recordingOff=false;break;
                case 10: z.blocks[4].bypassOff=false;break;
                case 11: z.process+=1; break;
                case 12: z.clockDomain+=1;break;
                case 13: a.binding=prior;break;
                case 14: z.prepare+=1;break;
                case 15: a.count=7;break;
                case 16: n.independentlyQuiet=false;break;
                case 17: n.orderedNativePair=false;break;
                case 18: z.publishedAt=now+1;break;
                case 19: a.blocks[0].firstRender=std::numeric_limits<U>::max(); break;
                case 20: p.retainedCaptureId=0;expected=L::waitForPilot;break;
                case 21: c.ownerCapture=nullptr;expected=L::waitForPilot;break;
                case 22: adjusted.actualPreWrite=false;c.ownerCapture=&adjusted;expected=L::waitForPilot;break;
                case 23: adjusted.existingDownstreamMute=false;c.ownerCapture=&adjusted;expected=L::waitForPilot;break;
                case 24: found.right=pos+offset+2;c.currentSearch=&found;expected=L::waitForPilot;break;
                case 25: changed[2].first+=1;c.spans=changed.data();expected=L::waitForPilot;break;
                case 26: found.binding=prior;c.currentSearch=&found;expected=L::waitForPilot;break;
                case 27: found.captureId+=1;c.currentSearch=&found;expected=L::waitForPilot;break;
                case 28: found.left=pos+offset+117;c.currentSearch=&found;expected=L::waitForPilot;break;
                case 29: c.samples.observedAt=now+1;expected=L::waitForPilot;break;
                case 30: c.samples.post=nullptr;expected=L::waitForPilot;break;
                case 31: z.clockEpoch=92;break;
                case 32: for (auto& q:z.blocks) q.systemTimeNs+=300000;break;
                case 33: for (unsigned i=1;i<count;++i) {
                    a.blocks[i].systemTimeNs+=200000u*i;
                    z.blocks[i].systemTimeNs+=200000u*i;
                } break;
                case 34: adjusted.channels=1;c.ownerCapture=&adjusted;expected=L::waitForPilot;break;
                case 35:
                    for (unsigned i=1;i<count;++i)
                        a.blocks[i].systemTimeNs=z.blocks[i].systemTimeNs=
                            a.blocks.front().systemTimeNs+i*15600000ull;
                    break; // coarse OS cadence is not the native DSP clock

            }
#ifdef BASELINE
            // Existing receipt-only projection cannot enforce the additional
            // native geometry because its interface receives none of these rows.
            check(reviewReceivedStoppedPilot(option.host,false,binding,now,&n,c,mac),expected);
#else
            check(reviewMeasuredStoppedPilot(option.host,false,binding,now,&n,p,c,mac),expected);
#endif
        }
    }
#ifndef BASELINE
    check(reviewMeasuredStoppedPilot(H::logic,true,binding,now,nullptr,{},{}),L::configuredV1);
    check(reviewMeasuredStoppedPilot(H::logic,false,binding,now,nullptr,{},{}),L::ineligible);
    const proposal::MacPilotInstalledRouteV2 au{M::studioAu,1,true,true,true,true,true};
    check(reviewMeasuredStoppedPilot(H::studioMac,false,binding,now,&witness,{},captured,&au),L::ineligible);
#endif
    std::cout << tests << " isolated scenarios; " << failures << " rule mismatches\n";
    return failures!=0;
}
