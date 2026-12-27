#include "../../src/measure/AutoCurrentAndHistoricalView.h"
#include "../../src/measure/AutoCurrentItemViewPoll.h"
#include <cstdlib>
#include <iostream>
using namespace hypha::measure_face;
using namespace hypha::measure_face::auto_display;
using namespace hypha::measure_face::current_item;
static void check (bool yes, const char* why) { if (!yes) { std::cerr << why << '\n'; std::exit (1); } }
int main()
{
    ViewValue current;
    const BodyKey native{1,2,3,4,5,6};
    const BodyKey resumed{1,2,7,8,9,10};
    auto receipt = [&] (BodyKey key, std::uint64_t poll, Phase phase) {
        return ViewPoll{poll, 1, {key,20,71,9,phase,VisibleMode::autoMeasure},
            StatusInput{Item::Gain,key,20,71,9,{}}};
    };
    check (current.replace(true,20,1,receipt(native,1,Phase::active)), "body actually meets ordinary display inputs");
    check (mayShowCurrentItem(Stage::normalBody,true,bool(current.visibleFor(20)),false), "current item after ETA");
    check (! mayShowCurrentItem(Stage::normalBody,true,bool(current.visibleFor(21)),false), "another logical run cannot draw cache");
    check (! mayShowCurrentItem(Stage::normalBody,true,true,true), "narrow reason takes precedence");
    check (! mayShowCurrentItem(Stage::preparing,true,true,false), "silent resume has no body label");
    check (! historicalSlot(true,true,false,false), "preparing or active owns the screen");
    check (current.replace(true,20,1,receipt(native,2,Phase::stopped)), "real stop clears the prefix");
    check (! current.replace(true,20,1,receipt(native,3,Phase::active)), "old take cannot revive");
    check (hasCurrentResult(20,20,0,1), "current partial observation owns view without save token");
    check (hasCurrentResult(20,0,8,0), "current terminal presentation keeps its slot");
    check (! hasCurrentResult(20,19,0,1), "foreign observation is not this run");
    check (! historicalSlot(true,false,true,false), "old archive deferred behind current result");
    check (! historicalSlot(true,false,false,true), "old archive deferred behind current Save UI");
    check (! historicalSlot(false,false,false,false), "unrelated mode or pair does not show old copy");
    check (historicalSlot(true,false,false,false), "previous explicit copy may be displayed separately");
    check (historicalSurface (true,false) == HistoricalSurface::keepPending, "same-view late receipt parks behind manual save");
    check (historicalSurface (false,true) == HistoricalSurface::dropNotice, "mode/pair replacement drops presentation only");
    check (historicalSurface (true,true) == HistoricalSurface::render, "same-scope parked receipt uses the historical surface");
    check (current.replace(true,20,1,receipt(resumed,4,Phase::active)), "same run fresh native take");
    check (! mayShowCurrentItem(Stage::terminal,true,true,false), "terminal heading cannot inherit body label");
    std::cout << "N1644/N1645 recovery view vs v62 active item / resume / current result\n";
}
