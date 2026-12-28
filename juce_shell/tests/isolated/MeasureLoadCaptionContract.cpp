#include "../../src/measure/MeasureLoadCaption.h"
#include <cassert>
#include <limits>
#include <string_view>
#include <iostream>
using hypha::measure_face::MeasureLoadCaption;
using hypha::measure_face::measureLoadCaption;
int main()
{
    using C=MeasureLoadCaption;
    assert(measureLoadCaption(true,161,161.f,71.f)==C::full);
    assert(measureLoadCaption(true,160,161.f,71.f)==C::compact);
    assert(measureLoadCaption(true,71,161.f,71.f)==C::compact);
    assert(measureLoadCaption(true,70,161.f,71.f)==C::none);
    assert(measureLoadCaption(false,900,161.f,71.f)==C::none);
    assert(measureLoadCaption(true,0,161.f,71.f)==C::none);
    assert(measureLoadCaption(true,100,0.f,0.f)==C::none);
    assert(measureLoadCaption(true,100,std::numeric_limits<float>::quiet_NaN(),90.f)==C::compact);
    // Longer Japanese advances use the same independent fallback.
    assert(measureLoadCaption(true,208,209.f,86.f)==C::compact);
    assert(measureLoadCaption(true,209,209.f,86.f)==C::full);
    static_assert (std::string_view (hypha::measure_face::measureLoadFallbackKey (false))
                   == "PRE and POST ran separately, so the time cannot be compared.");
    static_assert (std::string_view (hypha::measure_face::measureLoadFallbackKey (true))
                   == "PRE to POST time");
    std::cout<<"12/12 caption policy; rendering and clocks not tested\n";
}
