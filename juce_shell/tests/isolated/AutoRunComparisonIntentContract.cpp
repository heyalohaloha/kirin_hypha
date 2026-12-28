#include "../../src/measure/AutoRunComparisonIntent.h"
#include <cstdlib>
#include <iostream>
#include <initializer_list>
using namespace hypha::measure_face::auto_comparison;
static void check (bool ok, const char* cause)
{
    if (! ok) { std::cerr << cause << '\n'; std::exit (1); }
}
int main()
{
    const Intent opened {42,8,11};
    check (acceptReadOnlyIntent (opened,opened,true,true,11), "same terminal presentation");
    for (auto changed : {Intent{43,8,11},Intent{42,9,11},Intent{42,8,12},Intent{},Intent{42,0,11}})
        check (! acceptReadOnlyIntent (opened,changed,true,true,11), "no old menu on replaced or resumed result");
    check (! acceptReadOnlyIntent (opened,opened,false,true,11), "different mode generation");
    check (! acceptReadOnlyIntent (opened,opened,true,false,11), "different pair");
    check (! acceptReadOnlyIntent (opened,opened,true,true,0), "presentation no longer current");
    check (! acceptReadOnlyIntent (opened,opened,true,true,12), "manual result presentation changed independently");
    check (acceptReadOnlyIntent (opened,opened,true,true,11), "repeat read is non-consuming");
    std::cout << "N1648 frozen read-only intent is distinct from save and current run\n";
}
