#include "live_compare/LiveCompareGainRamp.h"
#include <cmath>
#include <iostream>
#include <limits>
using namespace hypha::live_compare;
int main(){
 GainRamp ramp;
 ramp.configure(std::numeric_limits<double>::quiet_NaN());
 bool normal=true;
 for(int i=1;i<=2400;i++){float v=ramp.next(0.5f);normal &= std::abs(v-(1.f-0.5f*i/2400.f))<1e-6f;}
 ramp.settle(std::numeric_limits<float>::quiet_NaN());
 normal &= ramp.settledAt(0.5f);
 ramp.lowerWithin(-1.f,1);
 normal &= ramp.next(0.5f)==0.5f;
 std::cout<<"normal="<<normal<<"\n";return normal?0:1;
}
