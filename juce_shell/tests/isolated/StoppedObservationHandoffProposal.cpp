#include "../../src/signal/StoppedObservationHandoffProposal.h"
#include <iostream>
using namespace hypha::signal_product::isolated;
constexpr std::uint64_t ms=1'000'000;
#define NEED(c) do {if(!(c)) { std::cerr << "unexpected lane at " << __LINE__ << '\n';return false; }} while(false)

bool exercise(unsigned frames, unsigned basis, unsigned failure)
{
    StoppedObservationHandoff seam;
    StoppedAlternateBinding route{12,20,31,41,1,2,true,true,true,true,0};
    StoppedProcessing pre{12,20,31,41,1,7,9,1000*ms,5000,5000,48000,frames,2,32,
                    static_cast<unsigned char>(basis),true,true,true};
    auto post=pre;post.prepare=2;post.render+=246;
    MeasuredPairOffset marker{12,20,31,41,1,2,pre.ns-1000,246,true};
    auto tick=[&]() {
        post.ns=pre.ns+1000; marker.observedNs=pre.ns-1000;
        const auto result=seam.choose(false,route,&pre,&post,&marker,post.ns);
        pre.ns+=(1000ULL*ms*frames)/48000;
        pre.render+=frames;post.render+=frames;
        ++pre.ordinal;++post.ordinal;++pre.preTurn;++post.preTurn;
        return result;
    };
    NEED(seam.choose(true,{},nullptr,nullptr,nullptr,0).lane==StoppedLane::configured);
    if(failure==1){route.coherentNativeProvider=false;NEED(tick().lane==StoppedLane::nativePrerequisite);return true;}
    NEED(seam.choose(false,route,&pre,nullptr,nullptr,pre.ns).lane==StoppedLane::gather);
    for(unsigned next=0;next<7;++next) NEED(tick().lane==StoppedLane::gather);
    if(failure==2) route.nativeQualification=false;
    if(failure==3) route.downstreamQuietAndMonitored=false;
    if(failure==4) ++route.generation;
    if(failure==5) marker.independentMarker=false;
    if(failure==6) post.realTime=false;
    if(failure) { NEED(tick().lane==StoppedLane::nativePrerequisite); return true; }
    const auto awaiting=tick();
    NEED(awaiting.lane==StoppedLane::readyForPress && awaiting.geometry.processingFrames==frames);
    route.currentPressToken=17;
    const auto begin=tick();
    NEED(begin.lane==StoppedLane::submitExactPair && begin.geometry.nextPreFrame==pre.render);
    NEED(tick().lane!=StoppedLane::submitExactPair);
    route.coherentNativeProvider=false;
    NEED(tick().lane!=StoppedLane::submitExactPair);
    route.coherentNativeProvider=true;
    for(unsigned fresh=0;fresh<8;++fresh) NEED(tick().lane!=StoppedLane::submitExactPair);
    return true;
}
bool rejectReplayAfterLossWithNewPress()
{
    StoppedObservationHandoff h;
    StoppedAlternateBinding r{12,20,31,41,1,2,true,true,true,true,0};
    StoppedProcessing p{12,20,31,41,1,7,9,1000*ms,5000,5000,48000,480,2,32,1,true,true,true};
    auto q=p; q.prepare=2;q.render+=246;
    std::array<StoppedProcessing,8> oldPre,oldPost;
    MeasuredPairOffset marker{12,20,31,41,1,2,0,246,true};
    auto step=[&] {
        q.ns=p.ns+1000;
        marker.observedNs=p.ns-1000;
        const auto answer=h.choose(false,r,&p,&q,&marker,q.ns);
        p.ns+=10*ms;
        ++p.ordinal;++q.ordinal;++p.preTurn;++q.preTurn;
        p.render+=480;q.render+=480;
        return answer.lane;
    };
    for(unsigned i=0;i<8;++i){
        oldPre[i]=p;oldPost[i]=q;oldPost[i].ns=p.ns+1000;
        NEED(step()==(i==7?StoppedLane::readyForPress:StoppedLane::gather));
    }
    const auto lossAt=oldPost.back().ns+2000;
    r.currentPressToken=17; // pending, not consumed
    NEED(h.choose(false,r,nullptr,nullptr,nullptr,lossAt).lane==StoppedLane::gather);
    r.currentPressToken=18; // different request must not unlock old buffered pairs
    for (unsigned index=0;index<oldPre.size();++index) {
        marker.observedNs=oldPre[index].ns-1000;
        NEED(h.choose(false,r,&oldPre[index],&oldPost[index],&marker,lossAt+1000).lane==StoppedLane::gather);
    }
    r.currentPressToken=17; // even with genuinely fresh blocks, cancelled press stays retired
    for(unsigned i=0;i<8;++i) NEED(step()==StoppedLane::gather);
    r.currentPressToken=19; // new evidence and new native press
    NEED(step()==StoppedLane::submitExactPair);
    return true;
}
int main() {
    for(const auto frame:{528u,480u,1024u,512u})
      for(const auto mode:{1u,2u,3u})
        for(unsigned test=0;test<=6;++test)
            if(!exercise(frame,mode,test)) return 1;
    if(!rejectReplayAfterLossWithNewPress()) return 1;
    std::cout<<"Synthetic handoff: 12 ready/press/one-shot, 72 rejected; configured-lane/no-receipt waiting kept. No native emission.\n";
}
