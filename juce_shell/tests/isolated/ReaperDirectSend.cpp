#include "../../src/live_compare/ReaperDirectSend.h"
using hypha::live_compare::reaperDirectMainSend;
static_assert(reaperDirectMainSend(true,false,1,0));
static_assert(!reaperDirectMainSend(true,true,1,0)); // nested intermediate sibling: depth delta still zero
static_assert(!reaperDirectMainSend(false,false,1,0)); // unresolved API must not look like no parent
static_assert(!reaperDirectMainSend(true,false,0,0));
static_assert(!reaperDirectMainSend(true,false,1,1) && !reaperDirectMainSend(true,true,1,-1));
int main() {}
