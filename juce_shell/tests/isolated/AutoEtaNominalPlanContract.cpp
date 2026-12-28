#include <cassert>
#include <iostream>
#include <limits>
#include "../../src/measure/AutoMeasuredEta.h"

using namespace hypha::measure_face;
enum class Badge { none, plan, updating, current, beyondPlan };

auto badge (bool running, const AutoMeasuredEta& eta, int measured, int ordinaryPlan)
{
    if (!running) return Badge::none;
    if (eta.minutes() <= 0) return measured == 0 && ordinaryPlan > 0 ? Badge::plan : Badge::updating;
    if (eta.minutes() <= ordinaryPlan && eta.exceedsNominalPlanMinutes(ordinaryPlan)) return Badge::beyondPlan;
    return Badge::current;
}
int main()
{
    constexpr double minute=60000., typical=30*minute;
    AutoMeasuredEta eta;
    assert(badge(true,eta,0,30)==Badge::plan);
    assert(badge(true,eta,1,30)==Badge::updating);
    eta.observe(7,typical,1.);
    assert(badge(true,eta,1,30)==Badge::current);
    eta.observe(7,typical+1.,2.);
    assert(eta.minutes()==30 && badge(true,eta,1,30)==Badge::beyondPlan);
    assert(badge(false,eta,1,30)==Badge::none);
    assert(badge(true,eta,1,0)==Badge::current);
    assert(badge(true,eta,1,33)==Badge::current);
    eta.observe(7,typical+1.,3.);
    assert(badge(true,eta,1,30)==Badge::current); // elapsed time takes ETA back to exactly 30
    eta.observe(7,typical+2*minute,4.);
    assert(eta.minutes()==32 && badge(true,eta,1,30)==Badge::current); // print 32, not >30
    eta.observe(7,0.,5.);
    assert(!eta.exceedsNominalPlanMinutes(30) && badge(false,eta,1,30)==Badge::none);
    eta.observe(8,typical/3,6.);
    assert(eta.minutes()==10 && !eta.exceedsNominalPlanMinutes(30));
    eta.observe(8,std::numeric_limits<double>::quiet_NaN(),7.);
    assert(!eta.exceedsNominalPlanMinutes(30) && badge(true,eta,1,30)==Badge::updating);
    std::cout<<"CANDIDATE: 12/12 nominal / current / held / no projected ETA, optics only\n";
}
