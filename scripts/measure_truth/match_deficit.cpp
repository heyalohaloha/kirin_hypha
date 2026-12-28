#include "app_compare/AppMatchStatusCopy.h"
#include <cmath>
#include <iostream>
#include <string_view>
using namespace hypha::app_compare;
static AppMatchStatusCopy::Amount observed(double gain,double deficit){
 PostAppSnapshot s{};s.generation=88;s.selectedPid=15;s.twoMix=s.hostLive=true;
 s.phase=PostAppSnapshot::Phase::ready;AppMatchStatusCopy c;c.observe(s);
 s.phase=PostAppSnapshot::Phase::matching;s.matchPercent=45;c.observe(s);
 s.phase=PostAppSnapshot::Phase::listening;s.matchPercent=100;
 s.dawSignal=s.appSignal=s.appFrameReceived=s.hearingApp=true;
 s.originalWindowTicksPerSource=matchWindowTicks;s.initialAppGainKnown=true;
 s.initialAppGainDb=static_cast<float>(gain);s.matchShortfallDb=static_cast<float>(deficit);
 c.observe(s);return c.currentAmount(s);
}
int main(){
 int n=0,fail=0;
 for(double deficit:{.1,.2,.3,.4,.49,.5,.51,1.}){
  const auto p=planMatch({-10.,-5.,100,100,8},{-13.,-4.+deficit,100,100,8},8);
  const auto a=observed(p.targetDb,p.shortfallDb());
  const bool raw=std::abs(p.shortfallDb()-deficit)<1e-8;
  const bool shown=a.key&&(deficit>0.5 ? (!a.signedGain&&std::abs(a.db-deficit)<1e-6) : (a.signedGain&&std::abs(a.db-p.targetDb)<1e-6));
  std::cout<<deficit<<'\t'<<p.shortfallDb()<<'\t'<<(a.key?a.key:"missing")<<'\t'<<a.db<<'\t'<<raw<<'\t'<<shown<<'\n';
  n+=2;fail+=!raw;fail+=!shown;
 }
 std::cerr<<n<<" rows "<<fail<<" outside\n";return fail?1:0;
}
