#include "../../src/signal/ProductStoppedMacPlanEntryV2.h"
#include <array>
#include <iostream>
#include <vector>
int main()
{
    using namespace hypha::signal_product::controller_plan;
    using namespace hypha::signal_product::proposal;
    using Lane = StoppedPlanLane;
    using Mac = MacPilotLaneV2;
    constexpr const char* families[]={"cubase_vst3","studio_au","studio_vst3","reaper_au","protools_aax"};
    constexpr Mac variants[]={Mac::cubaseVst3,Mac::studioAu,Mac::studioVst3,Mac::reaperAu,Mac::proToolsAax};
    constexpr unsigned wrappers[]={2,1,2,1,3};
    constexpr PilotBindingV2 request{1,2,3,4,5};
    const AuthorizedCaptureV2 capture{request,10,1810,1400,48000,2,true,true,false};
    const IndependentPilotMatchesV2 match{request,100,100,100,100,1400,true,true,true,true};
    std::vector<float> pre(1400,0.f), post(3600,0.f);
    std::uint32_t token=8;
    for(unsigned i=0;i<pre.size();++i)
    {
        token=token*1664525u+1013904223u;
        pre[i] = static_cast<float>(token>>18u)*1.e-7f-8.e-4f;
        post[2u*(90+i)]=pre[i]; post[2u*(90+i)+1]=-pre[i];
    }
    const StoppedPilotPcmView pcm{pre.data(),pre.size(),post.data(),post.size()/2,1080,6,7};
    const StoppedNativeProof proof{request,1001,2000,6,7,48000,true,true,true,true};
    for(unsigned i=0;i<5;++i)
    {
        const auto family=sameMacPilotFamily(families[i]);
        const MacPilotInstalledRouteV2 route{variants[i],static_cast<std::uint8_t>(wrappers[i]),true,true,true,true,true};
        const auto c=chooseStoppedMacPlan(family,false,route,request,1100,&proof,&capture,&match,pcm);
        auto noNative=route; noNative.nativeMonitoredRoute=false;
        auto proxy=route; proxy.sameProcess=false;
        auto wrong=route; wrong.wrapper=4;
        if(c.lane!=Lane::contentPlanV2||!c.content||c.content->receivedOrigin!=100
            ||chooseStoppedMacPlan(family,false,noNative,request,1100,&proof,&capture,&match,pcm).lane!=Lane::waitForNative
            ||chooseStoppedMacPlan(family,false,proxy,request,1100,&proof,&capture,&match,pcm).lane!=Lane::waitForNative
            ||chooseStoppedMacPlan(family,false,wrong,request,1100,&proof,&capture,&match,pcm).lane!=Lane::waitForNative
            ||chooseStoppedMacPlan(family,false,route,request,1100,&proof,&capture,&match).lane!=Lane::waitForPilot
            ||chooseStoppedMacPlan(family,false,route,request,1100,nullptr,&capture,&match,pcm).lane!=Lane::waitForNative)
            return 1;
    }
    if(chooseStoppedMacPlan(StoppedPilotHost::logic,true,{},request,1100,nullptr,nullptr,nullptr).lane!=Lane::configuredV1
       ||chooseStoppedMacPlan(StoppedPilotHost::logic,false,{},request,1100,nullptr,nullptr,nullptr).lane!=Lane::ineligible)
        return 1;
    std::cout<<"30 isolated Mac receipt positives and negatives + 2 unchanged Logic checks.\n";
}
