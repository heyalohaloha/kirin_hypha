#include "../../src/measure/AutoMeasuredEta.h"
#include <cassert>
#include <iostream>
#include <limits>
using hypha::measure_face::AutoMeasuredEta;
int main()
{
    constexpr double item = 9000.0; // planned cost of one item
    // The very first item already gives a time: the plan itself.
    AutoMeasuredEta eta;
    double now = 1000.0;
    eta.observe (10, 180 * item, now);
    assert (eta.minutes() == 27);
    // This run takes 1.5 times its plan: the number follows what really happens.
    int last = eta.minutes(), raised = 0;
    for (int left = 179; left >= 1; --left)
    {
        now += item * 1.5;
        eta.observe (10, left * item, now);
        assert (eta.minutes() >= 1);
        raised += eta.minutes() > last;
        last = eta.minutes();
        if (left == 100) { assert (eta.minutes() >= 22 && eta.minutes() <= 23); }
    }
    assert (raised == 1 && last == 1);           // one correction to the real pace, then only down
    eta.observe (10, 0.0, now + 1.0);
    assert (eta.minutes() == 0);                 // finished
    // A publication that covers two items (CPU shares the pink take) or a repeat keeps the time.
    AutoMeasuredEta jump;
    jump.observe (1, 30 * item, 1.0);
    jump.observe (1, 28 * item, 1.0 + 2 * item);
    jump.observe (1, 28 * item, 2.0 + 2 * item);
    assert (jump.minutes() == 5);
    // It counts down inside one long item, but never reaches zero before the item ends.
    AutoMeasuredEta longItem;
    longItem.observe (2, 130000.0, 0.0);
    assert (longItem.minutes() == 3);
    longItem.observe (2, 130000.0, 20000.0);
    assert (longItem.minutes() == 2);
    longItem.observe (2, 130000.0, 500000.0);
    assert (longItem.minutes() == 2);            // stalled: do not promise past 45 s
    // Points added by the refinement are not read as slowness.
    AutoMeasuredEta added;
    added.observe (3, 40 * item, 0.0);
    added.observe (3, 30 * item, 10 * item);
    added.observe (3, 35 * item, 10 * item + 1.0);
    assert (added.minutes() == 5);
    added.observe (3, 45 * item, 10 * item + 1.5);
    assert (added.minutes() == 7);
    // One slow item at the head of a continued list does not multiply the whole rest
    // (Logic, 12-24: 4 planned minutes were shown as 13). Lasting slowness still arrives.
    AutoMeasuredEta slowHead;
    slowHead.observe (6, 240000.0, 0.0);
    slowHead.observe (6, 219000.0, 80000.0);
    assert (slowHead.minutes() >= 4 && slowHead.minutes() <= 5);
    slowHead.observe (6, 120000.0, 480000.0);
    assert (slowHead.minutes() >= 5 && slowHead.minutes() <= 6);
    // Another run, a lost run, a bad clock and a bad plan show nothing old.
    added.observe (4, 20 * item, 10 * item + 2.0);
    assert (added.minutes() == 3);
    added.observe (0, 20 * item, 10 * item + 3.0);
    assert (added.minutes() == 0);
    AutoMeasuredEta bad;
    bad.observe (5, std::numeric_limits<double>::quiet_NaN(), 1.0); assert (! bad.minutes());
    bad.observe (5, 20 * item, std::numeric_limits<double>::infinity()); assert (! bad.minutes());
    bad.observe (5, 20 * item, 100.0); assert (bad.minutes() == 3);
    bad.observe (5, 19 * item, 50.0); assert (! bad.minutes());   // the clock went back
    // Strictly under 60 s, equal to 60 s, and a stabilised rise past 60 s
    // are different display buckets. None of these alter the input ETA.
    AutoMeasuredEta boundary;
    assert (! boundary.strictlyUnderOneMinute() && boundary.displayMinutes() == 0);
    boundary.observe (11, 59999.0, 100.0);
    assert (boundary.strictlyUnderOneMinute() && boundary.displayMinutes() == 1);
    boundary.observe (11, 60000.0, 101.0);
    assert (! boundary.strictlyUnderOneMinute() && boundary.displayMinutes() == 1);
    boundary.observe (11, 60001.0, 102.0);
    assert (! boundary.strictlyUnderOneMinute() && boundary.minutes() == 1 && boundary.displayMinutes() == 2);
    boundary.observe (11, 120000.0, 103.0);
    assert (! boundary.strictlyUnderOneMinute() && boundary.minutes() == 1 && boundary.displayMinutes() == 2);
    boundary.observe (12, 0.0, 104.0);
    assert (! boundary.strictlyUnderOneMinute() && boundary.displayMinutes() == 0);
    std::cout << "AUTO ETA: first item, real pace, double and repeated publications, long item, added points, new run pass\n";
}
