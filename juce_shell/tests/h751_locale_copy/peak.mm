#include <juce_core/juce_core.h>
#include <cmath>
#include <locale>
#include <clocale>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include "peak-functions.h"
int main() {
 using namespace hypha::history_inspection;
 const double vals[] = {12.5,-14.25,0.0,-0.0,0.001,-0.001,0.125,-0.125,
    std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()};
 // B-12641: one rounding (half away from zero), and zero carries no sign.
 const char* expected[] = {"+12.50","-14.25","0.00","0.00","+<0.01","-<0.01","+0.13","-0.13","---","---"};
 bool ok=true;
 for(auto loc:{"C","de_DE.UTF-8","tr_TR.UTF-8","fr_FR.UTF-8","de_DE.UTF-8"}) {
   if(!std::setlocale(LC_ALL,loc)) return 2;
   std::locale::global(loc[0]=='C' ? std::locale::classic() : std::locale(loc));
   unsigned same=0;
   for (unsigned i=0;i<sizeof(vals)/sizeof(vals[0]);++i) {
     const auto s=peakText(vals[i]);
     if(s==expected[i]) ++same;
     else std::printf("%s i=%u actual=%s expected=%s\n",loc,i,s.toRawUTF8(),expected[i]);
   }
   std::printf("%s %u/10\n",loc,same);
   ok=ok&&same==10;
 }
 return ok?0:1;
}
