#ifdef BASELINE
#include "signal/MeasuredStoppedCadenceProducerV2.h"
#else
#include "signal/MeasuredStoppedCadenceProducerV2.h"
#include <algorithm>
#include <cstring>
#include <optional>
#include <type_traits>
#define max(a,b) unexpected_windows_sdk_max_macro(a,b)
#include "signal/ProductStoppedCadenceRegistryV2.h"
#undef max
#endif
#include <cstring>
#include <iostream>
#ifdef BASELINE
namespace hypha::signal_product {
using CadenceWordV2=std::uint64_t;
struct CadenceAddressV2 { char project[65]{}, instance[65]{}; };
struct CadenceDiscoveryV2 {
    CadenceAddressV2 address, selected;
    CadenceWordV2 prepare {}, epoch {}, position {};
    std::uint32_t pid {}, rate {};
    std::uint8_t channels {}, precision {}, post {};
    char identity[128]{};
    MeasuredStoppedCadenceProducerV2::Window blocks {};
};
}
#endif
using namespace hypha::signal_product;
int main()
{
    static constexpr CadenceWordV2 at=1000000000;
    const auto endpoint=[](bool post){
        CadenceDiscoveryV2 x{};
        std::strcpy(x.address.project,post?"post-project":"pre-project");
        std::strcpy(x.address.instance,post?"POST":"PRE");
        std::strcpy(x.selected.project,"pre-project");
        std::strcpy(x.selected.instance,"PRE");
        std::strcpy(x.identity,"detached-build");
        x.post=post;
        x.prepare=15;x.epoch=28;x.position=37;x.pid=18;x.rate=48000;x.channels=2;x.precision=32;
        for(unsigned i=0;i<8;++i) x.blocks[i]={81200+i*128,1500000+i*2666667u,at-30000000+i*2666667u,128};
        return x;
    };
    unsigned bad=0;
    for (unsigned i=0;i<16;++i)
    {
        auto pre=endpoint(false), post=endpoint(true);
        auto when=at;
        switch(i) {
            case 0: break;
            case 1: std::strcpy(post.selected.instance,"OTHER");break;
            case 2: std::strcpy(post.selected.project,"OTHER");break;
            case 3: ++post.pid;break;
            case 4: ++post.position;break;
            case 5: post.channels=1;break;
            case 6: post.precision=64;break;
            case 7: post.rate=96000;break;
            case 8: ++post.identity[0];break;
            case 9: pre.epoch=0;break;
            case 10: pre.prepare=0;break;
            case 11: when+=110000000;break;
            case 12: case 13: break; // duplicate or retired
            case 14: pre.post=1;break;
            case 15: break; // newer PRE stopped snapshot appears before POST read
        }
        bool found=false; CadenceWordV2 observed=0;
#ifndef BASELINE
        StoppedCadenceRegistryV2 store;
        const auto token=store.publish(0,pre,at);
        if(i==12) store.publish(0,pre,at);
        if(i==13) store.forget(token);
        if(i==15) {pre.epoch=88; ++pre.blocks.back().arrivedNs; store.publish(token,pre,at);}
        if(const auto result=store.find(post,when)) {found=true; observed=result->epoch;}
#else
        (void)when;
#endif
        const auto expected=i==0 || i==15;
        const auto epoch=i==15?88u:28u;
        const bool pass=found==expected && (!expected || observed==epoch);
        std::cout<<i<<'\t'<<expected<<'\t'<<found<<'\t'<<observed<<'\t'<<(pass?"PASS":"FAIL")<<'\n';
        if(!pass) ++bad;
    }
    std::cerr<<"16 diagnostic registry cases, "<<bad<<" mismatches\n";
    return bad!=0;
}
