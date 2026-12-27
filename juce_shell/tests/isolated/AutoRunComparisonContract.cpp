#include "../../src/measure/AutoRunComparison.h"
#include <iostream>
#include <limits>

using namespace hypha::measure_face::auto_comparison;
struct Validate { bool require (bool x) { if (!x) failed++; count++; return x; } int failed = 0, count = 0; };
int main()
{
    Validate v;
    const Key gain {11,0,3,"L/R",Category::amplitude,Unit::dB,1000.,-24.,96000,0};
    const Key delay {10,0,3,"L/R",Category::delay,Unit::samples,20.,-18.,4096,4};
    const Key dyn {12,0,3,"L/R",Category::dynamics,Unit::dB,101.,-24.,96000,0};
    const Run a {17,{"Logic","AU",48000,128,0},true,{{gain,3,31,-1.},{delay,2,30,24.}}};
    Run b=a; b.id=18; b.ordinary[0].ordinal=19; b.ordinary[0].take=67;
    const auto same=compare(a,b);
    v.require(same.state==Result::State::ready && same.rows.size()==2);
    v.require(same.rows[0].delta==0. && same.rows[1].delta==0.);
    b.ordinary[0].value=5.; b.ordinary[1].value=38.; b.ordinary.push_back({dyn,20,113,2.});
    const auto changed=compare(a,b);
    v.require(changed.cards[1].matched==1 && largestByUnit(changed,Unit::dB).front().delta==6.);
    v.require(changed.cards[2].matched==0 && changed.cards[2].unavailable==1);
    v.require(largestByUnit(changed,Unit::samples).front().delta==14. && largestByUnit(changed,Unit::LU).empty());
    v.require(!largestByUnit(changed,Unit::dB,0).size());
    b.ordinary[0].value.reset();
    v.require(compare(a,b).cards[1].unavailable==1 && largestByUnit(compare(a,b),Unit::dB).empty());
    b.ordinary[0].value=std::numeric_limits<double>::quiet_NaN();
    v.require(compare(a,b).cards[1].matched==0);
    b.ordinary[0].value=5.;
    b.ordinary.push_back({gain,21,114,5.});
    v.require(compare(a,b).cards[1].matched==0 && compare(a,b).cards[1].unavailable==1);
    b.ordinary.pop_back();
    b.ordinary[0].key.hz=1000.25;
    v.require(compare(a,b).cards[1].matched==0 && compare(a,b).cards[1].unavailable==2);
    b.ordinary[0].key=gain; b.ordinary[0].take=0;
    v.require(compare(a,b).cards[1].matched==0);
    b.ordinary[0].take=67; b.condition.rate=44100;
    v.require(compare(a,b).state==Result::State::differentCondition);
    b.condition=a.condition; b.completed=false;
    v.require(compare(a,b).state==Result::State::invalid);
    v.require(compare(a,a).state==Result::State::sameRun);
    v.require(compare(a,b).rows.empty());
    std::cout << v.count-v.failed << "/" << v.count << " same-measurement comparisons; no substituted values\n";
    return v.failed ? 1 : 0;
}
