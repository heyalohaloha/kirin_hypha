#include "../../src/measure/AutoMeasuredEta.h"
#include <cassert>
#include <iostream>
#include <limits>
using hypha::measure_face::AutoMeasuredEta;
int main()
{
    AutoMeasuredEta a;
#ifdef H544_BASELINE
    const auto screen = [&] { return a.minutes(); };
#else
    const auto screen = [&] { return a.presentationMinutes(); };
#endif
    int n=0;
    const auto check=[&](bool x,const char* label){
        ++n;
        if(!x) std::cout<<"FAIL "<<label<<"\n";
        else std::cout<<"PASS "<<label<<"\n";
        return x;
    };
    unsigned ok=0;
    a.observe(42,100000.0,1000.0);
    ok+=check(screen()==2,"initial nominal estimate");
    a.observe(42,100000.0,44000.0);
    ok+=check(screen()==1 && a.strictlyUnderOneMinute(),"last-minute estimate still supported before the observation bound");
    a.observe(42,100000.0,46000.0);
    ok+=check(screen()==1 && a.strictlyUnderOneMinute(),"45 s boundary");
    a.observe(42,100000.0,46001.0);
    ok+=check(screen()==0 && a.minutes()==1,"one ms after exhaustion displays updating, not complete");
    a.observe(42,100000.0,62000.0);
    ok+=check(screen()==0 && a.minutes()==1,"no stale short time if product has not moved");
    a.observe(42,15000.0,63000.0);
    ok+=check(screen()==1 && a.strictlyUnderOneMinute(),"fresh plan observation resumes valid short estimate");
    a.observe(42,100000.0,63001.0);
    ok+=check(screen()>0 && !a.strictlyUnderOneMinute(),"a real larger plan still reports a rise");
    a.observe(42,0.0,63500.0);
    ok+=check(screen()==0 && a.minutes()==0,"actual terminal clears the estimate");
    a.observe(43,130000.0,64000.0);
    a.observe(43,130000.0,540000.0);
    ok+=check(screen()==2,"long historical bucket remains unchanged");
    a.observe(44,59000.0,541000.0);
    ok+=check(screen()==1 && a.strictlyUnderOneMinute(),"new run does not carry stale marker");
    a.observe(44,59000.0,std::numeric_limits<double>::quiet_NaN());
    ok+=check(screen()==0,"invalid clock clears the estimate");
    std::cout << ok << "/" << n << "\n";
    return ok==static_cast<unsigned>(n)?0:1;
}
