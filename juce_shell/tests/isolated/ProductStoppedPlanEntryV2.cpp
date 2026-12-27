#include "../../src/signal/ProductStoppedPlanEntryV2.h"
#include <array>
#include <iostream>
#include <vector>
namespace
{
using namespace hypha::signal_product::controller_plan;
using namespace hypha::signal_product::proposal;
bool exercise(StoppedPilotHost host, unsigned frames, unsigned fault)
{
    constexpr PilotBindingV2 requested {1,2,3,4,5};
    constexpr auto now = std::uint64_t{1001};
    StoppedNativeProof proof{requested,1000,1050,10,11,48000,true,true,true,true};
    const std::uint64_t head=1000+frames+17u;
    AuthorizedCaptureV2 capture {requested,1000,20000,9600,48000,2,true,true,false};
    IndependentPilotMatchesV2 matches{requested,head,head,head,head,9600,true,true,true,true};
    std::vector<float> pre(9600,0.f), post(38000,0.f);
    std::uint32_t token = 512;
    for (unsigned i=0;i<pre.size();++i)
    {
        token=token*1664525u+1013904223u;
        pre[i]=static_cast<float>(token>>18u)*1.e-7f-8.e-4f;
        const auto pos=2*(head-1000+i);
        post[pos]=pre[i]; post[pos+1]=-pre[i];
    }
    StoppedPilotPcmView pcm{pre.data(),pre.size(),post.data(),post.size()/2,now,10,11};
    const auto* release = &proof;
    const auto* record = &capture;
    switch (fault)
    {
        case 1: release=nullptr; break;
        case 2: proof.independentlyQuiet=false; break;
        case 3: proof.binding.press=77; break;
        case 4: proof.expiresAt=now; break;
        case 5: proof.knownStopped=false; break;
        case 6: record=nullptr; break;
        case 7: matches.centreUnique=false; break;
        case 8: matches.leadingVerified=false; break;
        case 9: ++capture.binding.program; break;
        case 10: capture.existingDownstreamMute=false; break;
        case 11: proof.orderedNativePair=false; break;
        case 12: proof.completelyLoaded=false; break;
        case 13: pcm.post=nullptr; break;
        case 14: for (unsigned i=1;i<post.size();i+=2) post[i]=0.f; break;
        case 15: pcm.observedAt = 990; break;
        case 16: ++pcm.postPrepare; break;
        case 17: ++pcm.observedAt; break;
        default: break;
    }
    const auto v=chooseStoppedPlan(host,false,requested,now,release,record,&matches,pcm);
    const auto expected = ! fault ? StoppedPlanLane::contentPlanV2 : fault<=5 || (fault>=11 && fault<=12)
        ? StoppedPlanLane::waitForNative : StoppedPlanLane::waitForPilot;
    return v.lane==expected && (v.content.has_value()==(fault==0))
        && (fault || (v.content->receivedOrigin==head && v.content->rate==48000));
}
}
int main()
{
    using Host=StoppedPilotHost;
    using Lane=StoppedPlanLane;
    constexpr std::array<Host,3> hosts{Host::studioWin,Host::sonarWin,Host::cubaseWin};
    constexpr std::array<unsigned,3> shapes{528,480,480};
    for (unsigned h=0;h<hosts.size();++h)
        for (unsigned f=0;f<=17;++f)
            if (! exercise(hosts[h],shapes[h],f)) return 1;
    if (chooseStoppedPlan(Host::logic,true,{},0,nullptr,nullptr,nullptr).lane!=Lane::configuredV1
        || chooseStoppedPlan(Host::logic,false,{},0,nullptr,nullptr,nullptr).lane!=Lane::ineligible
        || sameConfiguredPlan(480,512) || ! sameConfiguredPlan(512,512)) return 1;
    std::cout<<"54 isolated Windows plan checks; first receipt absent stays waiting. Existing v1 unchanged.\n";
}
