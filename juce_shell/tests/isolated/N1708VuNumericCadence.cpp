#include "../../src/HyphaLevelReadout.h"
#include "../../src/HyphaVuNeedleMotion.h"
#include <cstring>
#include <cassert>
#include <iostream>
int main() {
    hypha::level_readout::Display display;
    display.setInterval (500.0);
    KirinObservatoryFrame frame {};
    frame.meter.lufs_m = -30;
    auto previous = display.read(frame, 0).meter.lufs_m;
    int changes = 0;
    for(int ms=10; ms<=1000; ms+=10) {
        frame.meter.lufs_m = -30 + ms/100.0;
        auto current = display.read(frame,ms).meter.lufs_m;
        if(current!=previous) {++changes;previous=current;}
    }
    assert(changes == 2);
    ++frame.meter.generation; frame.meter.lufs_m = -10;
    assert(display.read(frame,1001).meter.lufs_m==-10);
    frame.meter.lufs_m = NAN;
    assert(std::isnan(display.read(frame,1002).meter.lufs_m));
    // Same live motion inputs, independent from the two numeric presentation schedules.
    using namespace hypha::hybrid_vu;
    NeedleState left, right, swappedLeft, swappedRight, originalLeft, originalRight;
    auto motion = NeedleStep::forSeconds (1.0/60.0);
    for (int tick=0; tick<600; ++tick)
    {
        const double l=.3+.1*std::sin(tick/17.), r=.2+.1*std::cos(tick/19.);
        motion.apply(left,l); motion.apply(right,r);
        motion.apply(originalLeft,l); motion.apply(originalRight,r);
        motion.apply(swappedLeft,r); motion.apply(swappedRight,l);
        assert(std::memcmp(&left.value,&originalLeft.value,sizeof(double))==0
            && std::memcmp(&right.value,&originalRight.value,sizeof(double))==0);
        assert(std::memcmp(&left.value,&swappedRight.value,sizeof(double))==0
            && std::memcmp(&right.value,&swappedLeft.value,sizeof(double))==0);
    }
    std::cout<<"changes per 1000 ms: "<<changes<<"; generation and absence immediate\n";
}
