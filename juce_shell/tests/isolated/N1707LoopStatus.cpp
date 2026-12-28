#include "../../src/HyphaPairingLoopText.h"
#include <cassert>
#include <cstring>
#include <iostream>
int main() {
 using hypha::live_compare::LoopPairingBlock;
 using hypha::pairing_loop_text::analysisStatus;
 for(auto block : {LoopPairingBlock::auCycle, LoopPairingBlock::aaxLoop}) {
  assert(*analysisStatus(KIRIN_SPECTRUM_WARMING_UP, block) != 0);
  assert(*analysisStatus(KIRIN_SPECTRUM_UNAVAILABLE, block) != 0);
 }
 assert(*analysisStatus(KIRIN_SPECTRUM_ACTIVE, LoopPairingBlock::none)==0);
 assert(*analysisStatus(KIRIN_SPECTRUM_ACTIVE, LoopPairingBlock::auCycle)!=0);
 assert(*analysisStatus(KIRIN_SPECTRUM_UNAVAILABLE, LoopPairingBlock::none)==0);
 std::cout<<"7 loop status boundary checks PASS\n";
}
