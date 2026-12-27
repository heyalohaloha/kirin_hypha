#include "signal/ProductStoppedPilotReceiveV2.h"
#include <cstdint>
#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <vector>

using namespace hypha::signal_product;
using namespace hypha::signal_product::controller_plan;

namespace
{
// This artificial input never goes to PRE, a plug-in, a host or a device.
std::vector<float> fixtureSignal (std::uint32_t trial)
{
    std::vector<float> s (2048);
    for (auto& x:s) {
        trial ^= trial << 13; trial ^= trial >> 17; trial ^= trial << 5;
        x = .001f * (static_cast<int>(trial >> 16) / 32768.f - 1.f);
    }
    return s;
}
enum class Form { exact, old_tail_same_path, old_binding, no_positive, invalid_late, shallow, not_authorized };
void issuedOnly (StoppedPilotHost host, unsigned geometry, Form mode,
                 const proposal::MacPilotInstalledRouteV2* mac)
{
    const proposal::PilotBindingV2 run {101,202,303,404,505};
    auto different = run;
    --different.press;
    const auto& described = mode == Form::old_binding ? different : run;
    const auto expected = fixtureSignal (202u);
    const auto old = fixtureSignal (201u);
    assert(expected != old);
    constexpr unsigned rate=48000, n=9216;
    constexpr std::uint64_t base=153600;
    const auto pos=2u*geometry + 1u;
    std::vector<float> pcm(n*2);
    const auto& in = mode==Form::old_tail_same_path ? old : expected;
    if (mode != Form::no_positive)
        for(unsigned i=mode==Form::shallow ? 1190u : 0u;i<in.size();++i) {
            pcm[2*(pos+i)]=in[i];
            pcm[2*(pos+i)+1]=in[i] * .81f;
        }
    std::vector<proposal::PilotCaptureBlockV2> spans;
    for (unsigned i=0;i<n;i+=geometry)
        spans.push_back({described,base+i,std::min(geometry,n-i),rate,true,true,false});
    const StoppedNativeProof native {run,100,500,14,27,rate,true,true,true,true};
    const proposal::AuthorizedCaptureV2 granted {
        described,base,base+n,expected.size(),rate,2,mode!=Form::not_authorized,true,false
    };
    // Mock correlation nominated position. The real worker's independent FFT
    // and its separate clock are expressly not replaced by this fixture.
    const StoppedPilotSearchV2 nomination {described,31,base,base+4096,base+pos,base+pos,true,true};
    const StoppedPilotCaptureViewV2 view {
        &granted,spans.data(),spans.size(),31,
        {expected.data(),expected.size(),pcm.data(),n,mode==Form::invalid_late ? 510ull : 299ull,14,27},&nomination
    };
    const auto decision = reviewReceivedStoppedPilot(host,false,run,320,&native,view,mac);
    if (mode==Form::exact) {
        assert(decision.lane == StoppedPlanLane::contentPlanV2);
        assert(decision.content->receivedOrigin == base+pos);
    } else {
        assert(decision.lane == StoppedPlanLane::waitForPilot);
        assert(!decision.content);
    }
    // No driver or owner may infer permission from even the exact fixture.
    assert(reviewReceivedStoppedPilot(host,false,run,320,nullptr,view,mac).lane == StoppedPlanLane::waitForNative);
    assert(reviewReceivedStoppedPilot(StoppedPilotHost::logic,true,run,320,nullptr,{}).lane == StoppedPlanLane::configuredV1);
}
}
int main()
{
    using H=StoppedPilotHost;
    using M=proposal::MacPilotLaneV2;
    struct Route { H host; unsigned geometry; proposal::MacPilotInstalledRouteV2 mac; };
    const Route routes[] {
        {H::studioWin,528,{}}, {H::sonarWin,480,{}}, {H::cubaseWin,512,{}}, {H::cubaseWin,1024,{}},
        {H::cubaseMac,512,{M::cubaseVst3,2,true,true,true,true,true}},
        {H::studioMac,480,{M::studioVst3,2,true,true,true,true,true}},
        {H::studioMac,528,{M::studioAu,1,true,true,true,true,true}},
        {H::reaperAuMac,256,{M::reaperAu,1,true,true,true,true,true}},
        {H::aaxMac,1024,{M::proToolsAax,3,true,true,true,true,true}},
    };
    for(const auto& r:routes)
        for(const auto mode:{Form::exact,Form::old_tail_same_path,Form::old_binding,Form::no_positive,
                            Form::invalid_late,Form::shallow,Form::not_authorized})
            issuedOnly(r.host,r.geometry,mode,r.mac.wrapper ? &r.mac : nullptr);
    std::puts("9 synthetic geometry rows; 63 content checks; 126 no-authority/unchanged Logic v1 checks; no host or output");
}
