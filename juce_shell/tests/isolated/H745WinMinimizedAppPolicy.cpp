#include "../../src/app_compare/WinMinimizedAppPolicy.h"
#include <cassert>
#include <iostream>
using namespace hypha::app_compare::win_minimized;
int main(){
 assert(visibleGeometry(true,true,false,true,false,true,false));
 assert(visibleGeometry(true,true,false,true,true,false,true));
 assert(!visibleGeometry(true,true,false,true,true,true,false)); // other space is not newly listed
 assert(!visibleGeometry(false,true,false,true,true,false,true));
 assert(!visibleGeometry(true,true,true,true,false,true,true));
 assert(!visibleGeometry(true,false,false,true,false,true,true));
 assert(!visibleGeometry(true,true,false,false,false,true,true));
 Candidate one[]={{42,123,true,true,false}};
 assert(choose(one,1).pid==42);
 Candidate two[]={{42,123,true,true,false},{43,124,true,true,true}};
 assert(choose(two,2).pid==43);
 two[0].activeSingle=true; assert(!choose(two,2).pid);
 two[0].activeSingle=two[1].activeSingle=false;assert(!choose(two,2).pid);
 Candidate otherId[]={{42,123,false,true,true},{43,124,true,true,false}};
 assert(choose(otherId,2).pid==43);
 Candidate broker[]={{42,123,true,false,true}};
 assert(!choose(broker,1).pid);
 Candidate noBirth[]={{42,0,true,true,true}};
 assert(!choose(noBirth,1).pid);
 Candidate noID[]={{42,123,false,true,true}};
 assert(!choose(noID,1).pid);
 Candidate duplicate[]={{42,123,true,true,true},{42,124,true,true,false}};
 assert(!choose(duplicate,2).pid);
 assert(!choose(nullptr,0).pid);
 std::cout<<"17 minimized/identity eligibility assertions passed\n";
}
