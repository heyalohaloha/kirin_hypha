#include "../../src/signal/StoppedObservationHandoffProposal.h"
#include <array>
#include <cstdint>
#include <iostream>
using namespace hypha::signal_product::isolated;
namespace
{
constexpr auto ms = std::uint64_t{1000000};
enum class Evidence { exact, noPartner, noIndependentMarker, prefetch, wrongPrepare, noQuiet, stalledNativeClock, wrongPress };
struct Example { const char* name; std::uint32_t processingFrames; std::uint8_t clockKind; };
bool exercise(Example example, Evidence evidence)
{
    StoppedObservationHandoff ingress;
    StoppedAlternateBinding binding{11,12,13,14,15,16,true,true,true,true,0};
    StoppedProcessing pre{11,12,13,14,15,31,51,1000*ms,20000,1000,48000,example.processingFrames,
                          2,32,example.clockKind,true,true,true};
    auto post=pre;
    post.prepare=16;
    post.render+=144;
    MeasuredPairOffset marker{11,12,13,14,15,16,pre.ns-1000,144,true};
    if (evidence==Evidence::noQuiet) binding.downstreamQuietAndMonitored=false;
    if (evidence==Evidence::noIndependentMarker) marker.independentMarker=false;
    if (evidence==Evidence::prefetch) post.realTime=false;
    if (evidence==Evidence::wrongPrepare) marker.postPrepare=99;
    unsigned started=0;
    for (unsigned i=0;i!=11;++i)
    {
        post.ns=pre.ns+2000;
        marker.observedNs=pre.ns-1000;
        binding.currentPressToken=(i>=8 && evidence!=Evidence::wrongPress)?7:0;
        const auto lane=ingress.choose(false,binding,&pre,evidence==Evidence::noPartner?nullptr:&post,&marker,post.ns).lane;
        if (lane==StoppedLane::submitExactPair) ++started;
        if (evidence==Evidence::exact && i<7 && lane!=StoppedLane::gather) return false;
        ++pre.ordinal; ++post.ordinal; ++pre.preTurn; ++post.preTurn;
        if (evidence!=Evidence::stalledNativeClock) {
            pre.render+=example.processingFrames;
            post.render+=example.processingFrames;
        }
        pre.ns+=2*ms;
    }
    return started==(evidence==Evidence::exact?1u:0u);
}
}
int main()
{
    // Fictional fixture dimensions; wrapper and product rendering are inspected
    // separately. AU/VST3/AAX differ only in the independent provider contract.
    constexpr std::array<Example,5> examples{{
        {"Cubase / VST3",480,1},{"Studio Pro / AU",528,2},
        {"Studio Pro / VST3",528,1},{"REAPER / AU",512,2},{"Pro Tools / AAX",1024,3}
    }};
    for (const auto& example : examples)
        for (unsigned e=0;e!=8;++e)
            if (!exercise(example,static_cast<Evidence>(e))) {
                std::cerr<<example.name<<": "<<e<<" failed\n";
                return 1;
            }
    std::cout<<"40 isolated observations: 5 exact one-press, 35 not prepared/invalid; no host/native processing.\n";
}
