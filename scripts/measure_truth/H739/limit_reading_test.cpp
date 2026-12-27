#include <cassert>
#include <iostream>
#include <limits>
#include <optional>
#if __has_include("ProductLimitReading.h")
#include "ProductLimitReading.h"
#else
// Old ProductToneGroup read the unrelated (default-zero) grid slot.
namespace hypha::signal_product::limit_reading {
inline double toneBound(double, double) {return 0;}
inline std::optional<double> upperTenths(double) {return {};}
constexpr bool isBound(unsigned q){return q==3;}
constexpr bool noSingle(unsigned q){return q>=5&&q<=8;}
}
#endif
int main(){
 using namespace hypha::signal_product::limit_reading;
 int n=0,fail=0;
 auto check=[&](bool v){++n;fail+=!v;};
 check(toneBound(-132.127, 0.)==-132.127);
 check(toneBound(-120.0, -152.66)==-152.66);
 for(int i=1;i<=2000;++i) {
  const double x=-i/13.;
  const auto u=upperTenths(x);
  check(u&&*u>=x&&*u-x<=0.10000000001);
 }
 for(double x : {0.,1.,std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}) check(!upperTenths(x));
 check(isBound(3)&&!isBound(5)&&!isBound(8));
 check(noSingle(5)&&noSingle(8)&&!noSingle(3));
 std::cout<<n<<" cases "<<fail<<" failures\n";return fail!=0;
}
