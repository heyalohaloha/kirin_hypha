#include "signal/ProductStoppedPilotReceiveV2.h"
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <vector>

using namespace hypha::signal_product;
using namespace hypha::signal_product::controller_plan;

struct Fixture
{
    proposal::PilotBindingV2 binding {51,52,53,54,55};
    std::vector<float> pilot, stereo;
    std::vector<proposal::PilotCaptureBlockV2> spans;
    StoppedNativeProof proven {binding,100,800,32,44,48000,true,true,true,true};
    proposal::AuthorizedCaptureV2 capture {};
    StoppedPilotSearchV2 search {};
    StoppedPilotCaptureViewV2 view {};
    const std::uint64_t base = 30000;
    std::size_t offset;

    // Independent waveform search for the fixture, not a replacement for the
    // already-authorized worker or its native observation/permissions.
    std::pair<std::uint64_t, bool> nominate(unsigned lane) const
    {
        std::size_t found = 0, hits = 0;
        for(std::size_t start=0; start<=4096; ++start) {
            double xx=0, yy=0, xy=0;
            for(std::size_t i=256;i<384;++i) {
                const double x=pilot[i], y=stereo[(start+i)*2+lane];
                xx+=x*x; yy+=y*y; xy+=x*y;
            }
            if (yy>1.e-12 && std::abs(xy)>=.9*std::sqrt(xx*yy)) { ++hits; found=start; }
        }
        return {base+found,hits==1};
    }
    Fixture (std::size_t block, std::size_t delay) : pilot(2048), stereo(6500 * 2), offset(delay)
    {
        std::uint32_t state = 11;
        for (auto& x : pilot) {
            state = state * 1664525u + 1013904223u;
            x = static_cast<int> (state >> 16) / 32768.f - 1.f;
        }
        for (std::size_t i = 0; i < pilot.size(); ++i) {
            stereo[(offset+i)*2] = .04f * pilot[i];
            stereo[(offset+i)*2+1] = -.06f * pilot[i];
        }
        for (std::size_t i = 0; i < 6500; i += block)
            spans.push_back ({binding,base+i,static_cast<std::uint32_t>(std::min(block,6500-i)),48000,true,true,false});
        capture = {binding,base,base+6500,pilot.size(),48000,2,true,true,false};
        const auto a = nominate(0), z = nominate(1);
        search = {binding,87,base,base+4096,a.first,z.first,a.second,z.second};
        view = {&capture,spans.data(),spans.size(),87,{pilot.data(),pilot.size(),stereo.data(),6500,200,32,44},&search};
    }
    StoppedPlanDecision check(StoppedPilotHost h, const proposal::MacPilotInstalledRouteV2* path=nullptr) const
    { return reviewReceivedStoppedPilot (h,false,binding,219,&proven,view,path); }
};

int main()
{
    using H=StoppedPilotHost;
    using L=StoppedPlanLane;
    using M=proposal::MacPilotLaneV2;
    const proposal::MacPilotInstalledRouteV2 paths[] {
        {M::cubaseVst3,2,true,true,true,true,true}, {M::studioAu,1,true,true,true,true,true},
        {M::studioVst3,2,true,true,true,true,true}, {M::reaperAu,1,true,true,true,true,true},
        {M::proToolsAax,3,true,true,true,true,true}
    };
    const H mac[] {H::cubaseMac,H::studioMac,H::studioMac,H::reaperAuMac,H::aaxMac};
    int accepted=0, rejected=0;
    for (auto block : {256,480,528,1024})
    for (auto delay : {0,1,479,480,527,528,1023,4096}) {
        Fixture f(block,delay);
        for (const auto host : {H::studioWin,H::sonarWin,H::cubaseWin}) {
            const auto v=f.check(host); assert(v.content && v.content->receivedOrigin == f.base+f.offset); ++accepted;
        }
        for (std::size_t k=0;k<5;++k) {
            const auto v=f.check(mac[k],&paths[k]); assert(v.content && v.content->receivedOrigin == f.base+f.offset); ++accepted;
        }
    }
    for (int k=0;k<17;++k) {
        Fixture f(528,480);
        switch(k) {
        case 0: f.capture.actualPreWrite=false; break;
        case 1: f.capture.existingDownstreamMute=false; break;
        case 2: f.spans[1].binding.epoch++; break;
        case 3: f.spans[1].first++; break;
        case 4: f.spans[1].bypassed=true; break;
        case 5: f.spans[1].realTime=false; break;
        case 6: f.spans[1].transportKnownStopped=false; break;
        case 7: f.search.binding.press++; break;
        case 8: f.search.captureId++; break;
        case 9: f.search.leftUnique=false; break;
        case 10: std::fill(f.stereo.begin(),f.stereo.end(),0.f); break;
        case 11: std::fill_n(f.stereo.begin()+f.offset*2,f.pilot.size()/4*2,0.f); break;
        case 12: for(std::size_t i=0;i<f.pilot.size();++i) f.stereo[(f.offset+i)*2+1]=.015f; break;
        case 13: f.search.right+=2; break;
        case 14: f.view.spanCount--; break;
        case 15: f.view.samples.postPrepare++; break;
        case 16: f.proven.independentlyQuiet=false; break;
        }
        assert(!f.check(H::cubaseWin).content); ++rejected;
    }
    Fixture f(528,480);
    assert(reviewReceivedStoppedPilot(H::unknown,false,f.binding,219,&f.proven,f.view).lane==L::ineligible);
    assert(reviewReceivedStoppedPilot(H::logic,true,f.binding,219,nullptr,{}).lane==L::configuredV1);
    assert(reviewReceivedStoppedPilot(H::aaxMac,false,f.binding,801,&f.proven,f.view,&paths[4]).lane==L::waitForNative);
    assert(reviewReceivedStoppedPilot(H::cubaseWin,false,f.binding,219,nullptr,f.view).lane==L::waitForNative);
    assert(reviewReceivedStoppedPilot(H::cubaseWin,false,f.binding,219,&f.proven,{}).lane==L::waitForPilot);
    assert(f.check(H::reaperAuMac,&paths[2]).lane==L::waitForNative);
    assert(f.check(H::reaperAuMac).lane==L::waitForNative);
    assert(f.check(H::cubaseWin,&paths[0]).lane==L::waitForNative);
    std::fill(f.stereo.begin(),f.stereo.end(),0.f);
    assert(!f.nominate(0).second && !f.nominate(1).second);
    std::printf("isolated PCM-origin fixture: %d exact-origin cases; %d malformed captures; 9 path/staleness/no-nomination checks\n",accepted,rejected);
}
