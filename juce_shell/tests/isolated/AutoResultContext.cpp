#include "signal/ProductAutoRunIdentity.h"
#include <cassert>
using namespace hypha::signal_product;
int main()
{
    const AutoResultContext start {9,11,13};
    auto changed=start;
    assert(autoContextMatches(start,changed,false));
    assert(isCurrentAutoPoint(7,7));
    changed[0]=10;
    assert(!autoContextMatches(start,changed,false)); // same POST, another PRE
    changed[0]=12;
    assert(!autoContextMatches(start,changed,false)); // returning to the old selection still has a new ticket
    changed=start;++changed[1];assert(!autoContextMatches(start,changed,false));
    changed=start;++changed[2];assert(!autoContextMatches(start,changed,false));
    assert(autoContextMatches(start,changed,false,14)); // only explicit completed point may carry view
    assert(!autoContextMatches(start,changed,false));   // admission / incoming points cannot use that override
    assert(!autoContextMatches(start,changed,true,14));
    assert(!autoContextMatches({},changed,false));
    assert(!isCurrentAutoPoint(7,8));
    assert(!isCurrentAutoPoint(0,0));
}
