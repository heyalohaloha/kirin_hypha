#include "../../src/HyphaChainReadoutCadence.h"
#include <cassert>
#include <iostream>
int main() {
    hypha::chain_timing::FooterCadence cadence;
    int presented=0;
    for(int n=0;n<=100;++n) presented += cadence.show(n/100.,42,true,true,false);
    assert(presented>=3 && presented<=4);
    assert(cadence.show(1.001,42,true,true,true)); // warn immediately
    assert(cadence.show(1.002,42,true,false,false)); // missing immediately
    assert(cadence.show(1.003,43,true,true,false)); // changed pair immediately
    assert(cadence.show(1.004,43,false,false,false)); // off immediately
    assert(cadence.show(NAN,43,false,false,false));
    assert(cadence.show(2.0,43,false,false,false));
    std::cout<<"footer updates "<<presented<<"/second, all boundary checks PASS\n";
}
