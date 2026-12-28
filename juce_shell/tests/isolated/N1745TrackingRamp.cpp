#include "reference_audition/ReferenceTrackingGain.h"
#include <cmath>
#include <iostream>
using namespace hypha::reference_audition;
int main(){
 TrackingGainRamp q;
 q.settle(1.f);
 auto first=q.next(0.5f,10);
 auto second=q.next(0.5f,20);
 bool firstGood=std::abs(first-0.95f)<1e-6f;
 bool nextGood=std::abs(second-0.9f)<1e-6f;
 auto before=q.value();
 q.settle(std::numeric_limits<float>::quiet_NaN());
 bool invalid=q.value()==before;
 std::cout<<firstGood<<nextGood<<invalid<<"\n";
 return firstGood&&nextGood&&invalid?0:1;
}
