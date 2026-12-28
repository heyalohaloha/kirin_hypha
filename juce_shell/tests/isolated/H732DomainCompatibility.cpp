#include "../../src/HyphaObservatoryContract.h"
#include "../../src/HyphaRestoreDisconnectFlag.h"
#include <cassert>
#include <iostream>
using namespace hypha::observatory;
int main(){
 for(auto role:{Role::pre,Role::post}) {
   // Derived scalar preferences from old VST3/AU PRE/POST QA fixtures: display_state_version=5, domain=0, size=3, 600x400.
   auto size=editorSizeFromState(5,savedSizePreset("3"),600,400);
   assert(size.width==600 && size.height==400);assert(savedDomainFromTokens(role,"0","")==Domain::level);
   for(auto malformed:{"","00","0x","-0","+0"," 0","5bad","99"})
     assert(savedDomainFromTokens(role,malformed,"measure")==Domain::level);
   for(auto domain:{"0","1","2","3","4","5"})
     assert(savedDomainFromTokens(role,domain,"")==domainFromState(role,static_cast<unsigned>(domain[0]-'0')));
 }
 assert(savedDomainFromTokens(Role::post,"0","measure")==Domain::measure);
 assert(savedDomainFromTokens(Role::pre,"0","measure")==Domain::level);
 assert(savedDomainFromTokens(Role::post,"5","")==Domain::measure); // prior 1.1.60 transitional state
 assert(hypha::state_restore::savedDisconnectFlag("1")==true);
 assert(hypha::state_restore::savedDisconnectFlag("0")==false);
 assert(!hypha::state_restore::savedDisconnectFlag(""));
 std::cout<<"legacy scalar size/domain, malformed extension and downgrade-compatible preference tests passed\n";
}
