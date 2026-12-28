#include "../src/app_compare/PostAppReceiptText.h"
#include <cassert>
#include <initializer_list>
#include <cstring>
int main() {
    using hypha::app_compare::noCurrentAppLevel;
    for (bool live : {false,true}) for (bool tail : {false,true})
      for (unsigned epoch : {0u,1u}) for(bool receipt : {false,true}) for(bool signal : {false,true}) {
        const auto text=noCurrentAppLevel(live,tail,epoch,receipt,signal);
        if(live&&!tail&&epoch&&receipt&&!signal) assert(text && std::strcmp(text,"Input received; no signal now")==0);
        else assert(!text);
    }
    hypha::app_compare::AppSilentInputHint hint;
    assert(!hint.observe(1, 7, true, 100.));
    assert(!hint.observe(1, 7, true, 3099.));
    assert(hint.observe(1, 7, true, 3100.));
    assert(!hint.observe(2, 7, true, 3101.)); // new selection
    assert(!hint.observe(2, 8, true, 6200.)); // new process
    assert(!hint.observe(2, 8, false, 9300.)); // fresh signal or unavailable
    assert(!hint.observe(2, 8, true, 9400.));
    assert(hint.observe(2, 8, true, 12400.));
    assert(!hint.observe(2, 8, true, 10.)); // monotonic clock reinitialization
    assert(!hint.observe(0, 8, true, 5000.));
    assert(!hint.observe(3, 8, true, 5100.));
    hint.reset(); // retained editor closed without going through APP layout
    assert(!hint.observe(3, 8, true, 15000.)); // same selection, but first visible sample again
    assert(!hint.observe(3, 8, true, 17999.));
    assert(hint.observe(3, 8, true, 18000.));
    hint.reset();
    hint.reset(); // visibility event and subsequent hidden editor timers are idempotent
    assert(!hint.observe(3, 8, false, 21000.));
    assert(!hint.observe(3, 8, true, 22000.));
    hypha::app_compare::AppSilentInputHint appWait;
    assert(!appWait.observe(4,9,true,0.,5000.));
    assert(!appWait.observe(4,9,true,4999.,5000.));
    assert(appWait.observe(4,9,true,5000.,5000.));
    assert(!appWait.observe(4,9,false,5001.,5000.));
    assert(!appWait.observe(4,9,true,10000.,5000.));
    assert(!appWait.observe(4,10,true,15000.,5000.));
    assert(!appWait.observe(5,10,true,20000.,5000.));
    assert(appWait.observe(5,10,true,25000.,5000.));
    appWait.reset();
    assert(!appWait.observe(5,10,true,50000.,5000.));
}
