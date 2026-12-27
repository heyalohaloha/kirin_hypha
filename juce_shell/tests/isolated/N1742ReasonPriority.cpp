#include "signal/PassiveObservation.h"
#include "signal/ProductAuClockReason.h"
#include <iostream>
using namespace hypha::signal_product;
int main(){
 using State=PassiveObservation::ReadState;
 unsigned total=0,bad=0;
 for(unsigned mask=1;mask<256;++mask){
  // Priority: offline, recording/bypass, playing, unknown transport,
  // position, render clock, output occupied, invalid native format.
  NativeBlockFacts f{};f.tick=1000000000;f.prepare=1;f.render=96000;f.position=4800;
  f.rate=48000;f.frames=480;f.channels=2;f.precision=32;f.wrapper=1;f.source=2;f.transport=f.recording=f.positionValid=1;
  if(mask&1)f.offline=1;
  if(mask&2)f.bypass=1;
  if(mask&4)f.transport=2;
  if(mask&8 && !(mask&4))f.transport=0;
  if(mask&16)f.positionValid=0;
  // 255 is the endpoint's own mark for no usable render clock. 0 is an AU whose plug-ins count for themselves.
  if(mask&32)f.source=255;
  if(mask&64)f.busy=1;
  if(mask&128)f.rate=0;
  State expected=mask&1?State::offlineRender:mask&2?State::recordingOrBypass:mask&4?State::playing:
    mask&8?State::transport:mask&16?State::projectPosition:mask&32?State::renderClock:
    mask&64?State::output:State::format;
  PassiveObservation o;HostEvidence out{};State actual=State::fresh;
  o.observeNativeBlock(f);
  const bool valid=o.read(out,f.tick,&actual);
  const bool pass=!valid&&actual==expected&&reason::blockedAuClock(actual)!=nullptr;
  ++total;bad+=!pass;
  if(!pass)std::cerr<<"mask "<<mask<<" expected "<<int(expected)<<" actual "<<int(actual)<<"\n";
 }
 std::cout<<"N1742 combined refusal precedence "<<total-bad<<"/"<<total<<"\n";
 return bad!=0;
}
