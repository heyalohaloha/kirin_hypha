#include "../../src/measure/SignalPlanEditAvailability.h"
#include <cassert>
#include <iostream>
using namespace hypha::measure_plan_edit;
int main(){
 unsigned n=0;
 for(auto rate:{44100u,48000u,88200u,96000u,176400u,192000u}){
   assert(waveChoices(true,false)==2 && editOffered(false,2));++n;
   assert(waveChoices(false,true)==1 && !editOffered(false,1));++n;
   assert(waveChoices(false,false)==0 && !editOffered(false,0));++n;
   assert(frequencyChoices(false,true,false,rate,rate)==0);++n;
   assert(frequencyChoices(true,true,false,rate,rate)>=2);++n;
   assert(frequencyChoices(true,false,true,rate,1)==0);++n;
   assert(frequencyChoices(true,false,true,rate,rate)==(rate==44100?9:10));++n;
   assert(!editOffered(true,11));++n;
 }
 assert(!allowsHz(true,true,false,0,48,100));
 assert(!allowsHz(true,false,true,48000,48000,21600));
 assert(allowsHz(true,true,false,48000,48000,21600));
 std::cout<<n+3<<" action/menu availability assertions passed\n";
}
