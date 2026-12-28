#include "../../src/HyphaVuNeedleMotion.h"
#define EXPECT_MONOTONE 1
// Explicit failures remain effective in Release builds compiled with NDEBUG.
using namespace hypha::hybrid_vu;
int main() {
    NeedleMotionPair p; p.setVisible(true);
    LiveReading a; a.coherent = true; a.channels = 2; a.needles[0].value=1;
    a.generation=4; a.wallNanos=2000000000; p.accept(a,2000000000); if (!(p.tick(0))) return 1;
    auto b=a; b.generation=3; b.wallNanos=1990000000; b.needles[0].value=0.25;
    p.accept(b,2000000000);
    if (!((p.position(0) == 1) == EXPECT_MONOTONE)) return 2;
    auto c=a; c.generation=5; c.needles[0].value=0.75;
    p.accept(c,2000000000); if (!(p.position(0)==0.75)) return 3; // same wall timestamp, new generation
    c.needles[0].value=0.125; p.accept(c,2000000000); if (!(p.position(0)==0.75)) return 4;
    p.setVisible(false); p.setVisible(true); b.aheadSeconds=1; p.accept(b,2000000000);
    if (!(p.position(0)==0.25)) return 5; // fresh attachment resets its epoch
}
