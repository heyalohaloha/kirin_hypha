#include "../../src/signal/MeasuredStoppedProcessingWindow.h"
#include <iostream>
using namespace hypha::signal_product::isolated;
constexpr std::uint64_t M=1'000'000;
#define NEED(x) do { if(!(x)){std::cerr << "line " << __LINE__ << '\n'; return false;} } while(false)
bool observe(std::uint32_t frame, std::uint8_t clock, std::int64_t k, const int fault)
{
    MeasuredStoppedProcessingWindow path;
    const auto cadence=(frame*1'000*M)/48'000;
    std::uint64_t stamp=1'000*M;
    constexpr auto prePrep=21u, postPrep=22u;
    StoppedProcessing p{112,20,30,31,prePrep,2,7,stamp,5000,105,48000,frame,2,32,clock,true,true,true};
    auto q=p; q.prepare=postPrep; q.render+=k;
    MeasuredPairOffset mark{p.process,p.route,p.pair,p.generation,p.prepare,q.prepare,stamp-10*M,k,true};
    for(unsigned i=0;i<8;++i)
    {
        p.ns=stamp; q.ns=stamp+200'000;
        mark.observedNs=p.ns-10*M;
        if(i==4)
        {
            if(fault==1) q.realTime=false;                    // ASIO-Guard/preload
            if(fault==2) ++q.preTurn;                        // prior PRE handoff
            if(fault==3) {++q.render;++mark.k;}              // unstable measured K
            if(fault==4) q.process++;
            if(fault==5) mark.independentMarker=false;       // no native independent proof
            if(fault==6) { p.ns+=100*M;q.ns+=100*M; }        // callback gap
            if(fault==7) {++p.ordinal;++q.ordinal;}          // lost correspondence
            if(fault==8) { p.stoppedProject=106;q.stoppedProject=106; } // seek/discontinuity
            if(fault==9) q.frames++;
            if(fault==10) q.generation++;
            if(fault==11) {p.nativeClock=0;q.nativeClock=0;} // relative receipt only
            if(fault==12) mark.observedNs=p.ns-35*M;        // regressed native proof
        }
        const bool accepted=path.push(p,q,mark,q.ns);
        if(fault && i==4){NEED(!accepted);NEED(!path.exactForNextPair(q.ns));return true;}
        NEED(accepted);
        if(i<7) NEED(!path.exactForNextPair(q.ns));
        ++p.ordinal;++q.ordinal;++p.preTurn;++q.preTurn;
        p.render+=frame;q.render+=frame;stamp+=cadence;
    }
    const auto next=path.exactForNextPair(q.ns);
    NEED(next && next.processingFrames==frame && next.nextPreFrame==p.render);
    NEED(!path.exactForNextPair(q.ns+100*M));
    path.invalidate();
    NEED(!path.exactForNextPair(q.ns));
    return true;
}
int main()
{
    // v32s receipt shapes only: Studio Pro 528, Sonar 480, Cubase 480,
    // REAPER 1024. Logic 512 and both offsets here are synthetic, not native claims.
    for(auto n:{528u,480u,1024u,512u})
        for(const auto mode:{1u,2u,3u})
            for(const auto k:{0,4096,-256})
            {
                if(!observe(n,static_cast<std::uint8_t>(mode),k,0)) return 1;
                for(int fault=1;fault<=12;++fault)
                    if(!observe(n,static_cast<std::uint8_t>(mode),k,fault)) return 2;
            }
    std::cout<<"36 accepted synthetic routes; 432 refused (prefetch, process/order/clock, seek, gap or unverified marker).\n";
}
