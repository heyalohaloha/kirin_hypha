#include "../../src/HyphaDisplayDecimal.h"
#include "../../src/app_compare/AppCompareMatch.h"
#include <cmath>
#include <iostream>
#include <iomanip>
#include <algorithm>
using hypha::display_decimal::rounded;
using namespace hypha::app_compare;
int main(){
 std::cout<<std::setprecision(12)<<"rate\tinner_ceiling_dbtp\trequired_gain_db\tsource_peak_dbtp\tinner_safe_gain_db\texpected_shortfall_db\tdisplay_db\terror_db\tfixed_old_safe_gain_db\tfixed_old_shortfall_db\tstatus\n";
 int fails=0;
 for(int rate:{44100,48000,96000})for(double inner:{-1.05,-1.075,-1.10})for(double need:{-3.,0.,.1,1.,3.,6.})for(double peak:{-6.,-3.,-1.,-.1}){
  // Independent producer contract example with no additional range limit.
  const double safe=inner-peak;
  const double shortfall=std::max(0.,need-safe);
  const auto display=rounded(shortfall,1);
  const auto err=std::abs(display-shortfall);
  const MatchFacts a{-18.+need,-8.,100,100,7,(unsigned)rate},b{-18.,peak,100,100,7,(unsigned)rate};
  const auto fixed=planMatch(a,b,7);
  const bool ok=err<=.05+1e-12; fails+=!ok;
  std::cout<<rate<<'\t'<<inner<<'\t'<<need<<'\t'<<peak<<'\t'<<safe<<'\t'<<shortfall<<'\t'<<display<<'\t'<<err<<'\t'<<fixed.safeMaximumDb<<'\t'<<fixed.shortfallDb()<<'\t'<<(ok?"MODEL_PASS":"MODEL_FAIL")<<'\n';
 }
 return fails?1:0;
}
