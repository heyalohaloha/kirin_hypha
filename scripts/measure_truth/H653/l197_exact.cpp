#include "HyphaCueTimelineRows.h"
#include <iostream>
int main(){
  using hypha::reference_ui::cueTimelineRows;
  int n=0;
  for (int height: {0, 6, 8, 14, 20, 24, 30, 48, 64})
    for(int label:{0,8,12,14,16,24,40}){
      const auto r=cueTimelineRows(height,label);
      if (r.labelHeight<0 || r.trackHeight<0 || r.labelHeight+r.trackHeight!=height ||
          (height>=6 && r.trackHeight<6))return 1;
      ++n;
    }
  std::cout << n << " exact geometry cases PASS; regular 24 = ";
  const auto r=cueTimelineRows(24,14);
  std::cout << r.labelHeight << "/" << r.trackHeight << "\n";
}
