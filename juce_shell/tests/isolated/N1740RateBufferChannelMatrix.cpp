#include "../../src/signal/PassiveObservation.h"
#include "../../src/signal/HostBuffer.h"
#include <array>
#include <iostream>
#include <cassert>
using namespace hypha::signal_product;
int main()
{
 unsigned count=0, fixedReady=0, variableRejected=0;
 for(unsigned rate:{44100,48000,88200,96000,176400,192000})
 for(unsigned geometry:{32,64,128,256,441,480,512,1024,2048,0})
 for(unsigned channels:{1,2})
 for(unsigned wrapper:{1,2,3}){
    NativeBlockFacts f{};
    f.tick=980000000;f.prepare=7;f.wrapper=static_cast<std::uint8_t>(wrapper);
    f.source=wrapper==1?2:wrapper==2?1:3;
    f.rate=rate;f.frames=geometry?geometry:512;f.channels=static_cast<std::uint8_t>(channels);
    f.precision=32;f.positionValid=f.transport=f.recording=1;
    PassiveObservation ingress;
    assert(!ingress.observeNativeBlock(f));
    f.tick+=10000000;f.render+=f.frames;
    if(!geometry)f.frames=1024;
    const auto ready=ingress.observeNativeBlock(f);
    HostEvidence observed{};
    const bool read=ingress.read(observed,f.tick+1);
    assert(ready==read);
    if(geometry){assert(read && observed.rate==rate && observed.frames==geometry && observed.channels==channels);++fixedReady;}
    else {assert(!read);++variableRejected;}
    const unsigned buffer=geometry?geometry:1024;
    BufferEvidence valid{buffer,8,f.prepare,f.tick,BufferSource::logicDevice,true};
    assert(freshConfiguredBuffer(valid,f.prepare,f.tick+250000000,8));
    assert(!freshConfiguredBuffer(valid,f.prepare,f.tick+250000001,8));
    // The actual callback does not determine configured device buffer; keep distinct evidence.
    if(wrapper==1 && geometry==512){valid.frames=1024;assert(freshConfiguredBuffer(valid,f.prepare,f.tick,8));}
    std::cout << rate<<','<<geometry<<','<<channels<<','<<wrapper<<','<<read<<','<<static_cast<unsigned>(ingress.lastReason())<<'\n';
    ++count;
 }
 std::cout << "cases="<<count<<" fixedReady="<<fixedReady<<" variableRejected="<<variableRejected<<" (passive observation, not start)"<<'\n';
}
