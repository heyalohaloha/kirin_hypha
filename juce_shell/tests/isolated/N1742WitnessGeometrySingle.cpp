#include "signal/LeakWitness.h"
#include "signal/LeakWitness.cpp"
#include <iostream>
using namespace hypha::signal_product;
using O=WitnessObservation;
int main(){
 unsigned failures=0;
 auto expect=[&](bool ok,const char* why){std::cout<<why<<" "<<(ok?"PASS":"FAIL")<<"\n"; failures+=!ok;};
 const auto base=[](){
  NativeBlockFacts f{};f.prepare=1;f.tick=1000000000;f.render=96000;f.position=4800;
  f.rate=48000;f.frames=480;f.channels=2;f.precision=32;f.wrapper=1;f.source=2;
  f.transport=1;f.recording=1;f.positionValid=1;return f;};
 for(unsigned n=0;n<7;++n){
  LeakWitness witness; const auto f0=base();witness.bind(20);
  witness.observe(20,f0,O::quiet);
  expect(witness.current(20,f0.tick)==O::quiet,"valid initial absolute witness");
  auto f=f0;f.tick+=10000000;f.render+=f.frames;
  switch(n){
   case 0:f.rate=0;break; case 1:f.rate=384001;break;
   case 2:f.channels=0;break;case 3:f.channels=3;break;
   case 4:f.precision=16;break;case 5:f.wrapper=0;break;
   case 6:f.source=1;break;
  }
  witness.observe(20,f,O::quiet);
  expect(witness.current(20,f.tick)==O::invalid,"contradictory callback must not certify quiet");
  // Invalid positive input is not allowed to certify an interval, but must
  // still remain a positive-only leak marker for unrelated POST checks.
  f.tick+=10000000;f.render+=f.frames;witness.observe(20,f,O::heard);
  expect(witness.sounding(20,f.tick),"heard input still visible for positive leak detection");
 }
 // Rate or channel change without prepare cannot heal the preceding span.
 for(unsigned n=0;n<3;++n){
  LeakWitness witness;auto f=base();witness.bind(27);witness.observe(27,f,O::quiet);
  const auto pinned=witness.epoch(27);
  const auto first=f.render;f.tick+=10000000;f.render+=f.frames;
  if(n==0)f.rate=96000;else if(n==1)f.channels=1;else f.precision=64;
  witness.observe(27,f,O::quiet);
  expect(witness.epoch(27)!=pinned,"geometry transition starts a new observation epoch");
  expect(witness.observation(27,first,f.render+f.frames,f.tick)==O::invalid,"old/new span not continuous");
 }
 std::cout<<failures<<" failures\n";return failures?1:0;
}
