#include "measure/MeasureLoadProof.h"
#include "signal/AutoCpuWindowCount.h"
#include <iostream>
int main(){using namespace hypha::measure_face;using namespace hypha::signal_product;
 int n=0;for(unsigned raw:{87u,88u,107u,108u,187u,93u,46u,200u}){
  auto total=autoCpuExpectedBlocks(raw*2048u,2048u);auto warm=total?total-autoCpuWarmupBlocks:0;
  bool observed=loadReportable(warm),tail=loadTailIsP99(warm);
  bool pass=observed==(raw>=88)&&tail==(raw>=108);n+=!pass;std::cout<<raw<<'\t'<<warm<<'\t'<<observed<<'\t'<<tail<<'\t'<<pass<<'\n';}return n!=0;}
