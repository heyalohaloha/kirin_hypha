#include "signal/LeakWitness.cpp"
#include "signal/StoppedMeasurementScope.h"
#include <iostream>
using namespace hypha::signal_product;
using O=WitnessObservation;
int main(){
 unsigned bad=0,checks=0;
 auto ck=[&](bool ok){++checks;bad+=!ok;};
 auto bank=std::make_unique<WitnessBank>(); StoppedOwner owner;
 for(Word serial=1;serial<=1000;++serial){
  const auto s=bank->install(serial);
  ck(s!=WitnessBank::missing);
  NativeBlockFacts f{};f.prepare=1;f.tick=1000000000+serial*10000000;
  f.render=96000;f.position=4800;f.rate=48000;f.frames=480;f.channels=2;f.precision=32;
  f.wrapper=1;f.source=2;f.transport=f.recording=f.positionValid=1;
  bank->observe({s,serial},f,O::quiet);
  ck(owner.press(serial,f.tick,[]{return true;}));
  ck(owner.blocks(serial+1));
  bank->remove({s,serial});
  owner.advance(serial,0,f.tick); // old lease can no longer block next
  ck(!owner.blocks(serial+1));
  // A stale old serial cannot attach to a recycled witness cell.
  bank->observe({s,serial},f,O::heard);
  const auto next=bank->install(1000+serial);
  ck(next==s);
  WitnessBank::Group group;group.observed.push_back({next,1000+serial});
  ck(bank->current(group,f.tick)==O::invalid);
  bank->remove({next,1000+serial});
 }
 for(unsigned rate:{44100u,48000u,96000u,192000u})
 for(unsigned n:{64u,441u,480u,512u,2048u}){
  LeakWitness witness;ck(witness.bind(rate));NativeBlockFacts f{};
  f.prepare=1;f.tick=86400ULL*1000000000;f.render=std::int64_t(86400)*rate;
  f.rate=rate;f.frames=n;f.wrapper=1;f.source=2;f.channels=2;f.precision=64;
  f.transport=f.recording=f.positionValid=1;
  witness.observe(rate,f,O::quiet);ck(witness.current(rate,f.tick)==O::quiet);
  f.tick+=1000000;f.render=INT64_MAX-n+1;witness.observe(rate,f,O::quiet);
  ck(witness.current(rate,f.tick)==O::invalid);
  f.render=INT64_MAX-n;f.tick+=1000000;witness.observe(rate,f,O::quiet);
  ck(witness.current(rate,f.tick)==O::quiet);
 }
 std::cout<<"N1742 isolated lifecycle and 24h/overflow "<<checks-bad<<"/"<<checks<<" successful\n";
 return bad!=0;
}
