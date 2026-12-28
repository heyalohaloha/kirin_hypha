#include "../../src/signal/ProductPilotMacPlanV2.h"
#include <array>
#include <iostream>
#include <vector>
namespace
{
using namespace hypha::signal_product::proposal;
struct Family { MacPilotLaneV2 lane; std::uint8_t wrapper; };
bool exercise (Family f, unsigned invalid)
{
    constexpr PilotBindingV2 id {1,2,3,4,5};
    constexpr unsigned prefix=480, samples=9600, frames=samples+prefix+97;
    MacPilotInstalledRouteV2 route { f.lane,f.wrapper,true,true,true,true,true };
    AuthorizedCaptureV2 receipt { id,100,100+frames,samples,48000,2,true,true,false };
    IndependentPilotMatchesV2 evidence { id,100+prefix,100+prefix,100+prefix,100+prefix,samples,true,true,true,true };
    std::vector<float> original (samples), post (2u * frames);
    std::uint32_t state=87;
    for (unsigned i=0;i<samples;++i)
    {
        state = state * 1664525u + 1013904223u;
        original[i] = static_cast<float> ((state >> 13u) & 0x3fffu) * 1.e-7f - 8.e-4f;
        post[2u*(i+prefix)] = original[i];
        post[2u*(i+prefix)+1] = -original[i];
    }
    if (invalid == 1) route.noHelper=false;
    if (invalid == 2) route.nativeLoadObserved=false;
    if (invalid == 3) route.nativeMonitoredRoute=false;
    if (invalid == 4) route.nativeTransportStopped=false;
    if (invalid == 5) route.wrapper = 9;
    if (invalid == 6) route.lane = MacPilotLaneV2::logicAu;
    if (invalid == 7) ++evidence.binding.press;
    if (invalid == 8) receipt.existingDownstreamMute=false;
    if (invalid == 9) for (unsigned i=0;i<frames;++i) post[2u*i+1]=0.f;
    const auto v=confirmMacPilotOriginV2 (route,receipt,evidence,original.data(),original.size(),post.data(),frames);
    return invalid ? ! v.accepted : v.accepted && v.postFirstFrame==100+prefix;
}
}
int main()
{
    constexpr std::array<Family,5> families {{
        {MacPilotLaneV2::cubaseVst3,2},{MacPilotLaneV2::studioAu,1},{MacPilotLaneV2::studioVst3,2},
        {MacPilotLaneV2::reaperAu,1},{MacPilotLaneV2::proToolsAax,3}
    }};
    for (const auto f : families)
        for (unsigned fail=0;fail<10;++fail)
            if (! exercise(f,fail)) return 1;
    std::cout<<"50 isolated receipt cases: Mac-specific exclusions; existing Logic unchanged.\n";
}
