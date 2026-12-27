#include "../src/app_compare/PostAppInPlaceMatch.h"
#include <iostream>
using namespace hypha::app_compare;
int main() {
 std::cout<<"phase\ttwoMix\thostLive\treturning\tpaused\tmatch100\tdawSignal\tappSignal\tframe\thearingApp\tAPP_offer\tmenu_match\tmenu_choose\tmenu_end\tstale_match\n";
 unsigned long rows=0;
 for(int p=0;p<8;++p) for(unsigned flags=0;flags<512;++flags) {
    PostAppSnapshot s{};s.phase=static_cast<PostAppSnapshot::Phase>(p);s.generation=17;s.selectedPid=42;
    s.twoMix=flags&1;s.hostLive=flags&2;s.awaitingAOutput=flags&4;s.matchPaused=flags&8;
    s.matchPercent=(flags&16)?100:0;s.dawSignal=flags&32;s.appSignal=flags&64;s.appFrameReceived=flags&128;s.hearingApp=flags&256;
    auto a=appSideOffer(s);
    auto m=[&](int item,unsigned gen){return static_cast<int>(compareMenuAction(s,item,gen,42));};
    if(m(4,16)!=0)return 2;
    std::cout<<p<<'\t'<<s.twoMix<<'\t'<<s.hostLive<<'\t'<<showsAppReturnPending(s)<<'\t'<<s.matchPaused<<'\t'<<(s.matchPercent==100)<<'\t'<<s.dawSignal<<'\t'<<s.appSignal<<'\t'<<s.appFrameReceived<<'\t'<<s.hearingApp<<'\t'<<(a?static_cast<int>(*a):-1)<<'\t'<<m(4,17)<<'\t'<<m(1,17)<<'\t'<<m(2,17)<<'\t'<<m(4,16)<<'\n';
    ++rows;
 }
 std::cerr<<rows<<" synthetic combinations; no state changes or audio test\n";
 return rows==4096?0:1;
}
