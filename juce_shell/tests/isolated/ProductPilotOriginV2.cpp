#include "../../src/signal/ProductPilotOriginV2.h"
#include <array>
#include <iostream>
#include <vector>
#include <limits>

namespace
{
using namespace hypha::signal_product::proposal;
typedef std::uint64_t Frame;
struct NativeCase { unsigned frames; bool prefetch; unsigned channels; };
bool exercise (NativeCase c, unsigned fail)
{
    constexpr PilotBindingV2 evidence { 1, 2, 3, 4, 5 };
    const Frame start = 10001 + c.frames / 2;
    constexpr Frame length = 9600;
    const Frame end = start + length + 10000;
    // Pre/post packets may partition differently; acquisition is done by the
    // existing non-RT owner. Here the measured bins are already on local POST.
    AuthorizedCaptureV2 source { evidence, 10000, end, length, 48000,
                                 static_cast<std::uint8_t> (c.channels), true, true, c.prefetch };
    IndependentPilotMatchesV2 proof { evidence, start, start - 1, start, start + 1, length,
                                      true, true, true, c.channels == 2 };
    switch (fail)
    {
        case 1: ++proof.binding.press; break;
        case 2: ++proof.binding.epoch; break;
        case 3: ++proof.binding.program; break;
        case 4: proof.centreUnique = false; break;
        case 5: proof.leadingVerified = false; break;
        case 6: proof.trailingOrigin += 3; break;
        case 7: source.actualPreWrite = false; break;
        case 8: source.existingDownstreamMute = false; break;
        case 9: source.captureEnd = start + length - 1; break;
        case 10: source.captureEnd = 0; break;
        case 11: proof.otherLaneVerified = false; break;
        case 12: proof.centreOrigin = UINT64_MAX; break;
        default: break;
    }
    const bool allowed = ! c.prefetch && (fail == 0 || (fail == 11 && c.channels == 1));
    const auto result = contentOrigin (source, proof);
    return result.accepted == allowed && (! allowed || result.postFirstFrame == start);
}
bool exactPcm (unsigned chunkSize)
{
    constexpr PilotBindingV2 id {1,2,3,4,5};
    constexpr Frame start = 12000, length = 2048;
    const auto position = start + chunkSize + 3u;
    std::vector<float> pre (length);
    std::uint32_t sequence = 947u;
    for (auto& x : pre)
    {
        sequence = sequence * 1664525u + 1013904223u;
        x = static_cast<float> ((sequence >> 12u) & 0xffffu) * 1.e-8f - 3.e-4f;
    }
    std::vector<double> post (2u*(length + chunkSize+32u));
    for (std::size_t i = 0; i != pre.size(); ++i)
    {
        const auto offset = 2u * (position - start + i);
        post[offset] = pre[i] * 2.;
        post[offset+1] = pre[i] * -1.5;
    }
    const AuthorizedCaptureV2 source { id,start,start+post.size()/2,length,48000,2,true,true,false };
    PilotCaptureContinuityV2 coherent (source);
    for (Frame here = start; here < source.captureEnd;)
    {
        const auto frames = static_cast<std::uint32_t> (
            source.captureEnd-here < chunkSize ? source.captureEnd-here : chunkSize);
        if (! coherent.accept ({id,here,frames,48000,true,true,false})) return false;
        here += frames;
    }
    if (! coherent.complete()) return false;
    PilotCaptureContinuityV2 broken (source);
    if (! broken.accept ({id,start,chunkSize,48000,true,true,false})
        || broken.accept ({id,start+chunkSize+1,chunkSize,48000,true,true,false})
        || broken.accept ({id,start+chunkSize,chunkSize,48000,true,true,false})
        || broken.complete()) return false;
    auto check = [&] (Frame origin) {
        return verifyRawPilotApertures (source,pre.data(),pre.size(),post.data(),post.size()/2,origin);
    };
    if (! check (position) || check (position+5) || check (start-1)) return false;
    const auto rightLead = 2u * (position-start+length/8u)+1u;
    post[rightLead] = std::numeric_limits<double>::quiet_NaN();
    if (check (position)) return false;
    post[rightLead] = 0.;
    const auto trailing = 2u * (position-start+length*6/8u);
    for (std::size_t i=trailing;i<trailing+length/4u;++i) post[i]=0.;
    return ! check (position);
}
}
int main()
{
    // 528/480 and a different Cubase guard mode are dimensions, not measurements.
    constexpr std::array<NativeCase,6> examples{{
        {528,false,2},{480,false,2},{480,false,1},{256,false,2},{480,true,2},{528,true,2}
    }};
    for (const auto example : examples)
        for (unsigned test=0;test<13;++test)
            if (! exercise (example,test)) return 1;
    for (const auto frames : {480u,528u,256u}) if (! exactPcm (frames)) return 1;
    std::cout<<"78 isolated content-boundary cases plus 3 PCM controls; no host emission or admission.\n";
}
