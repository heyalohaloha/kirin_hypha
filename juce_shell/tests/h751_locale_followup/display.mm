#define JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED 1
#define JUCE_USE_CURL 0
#define JUCE_MODAL_LOOPS_PERMITTED 0
#include <juce_core/juce_core.h>
#include <clocale>
#include <cstdio>
#undef NDEBUG
#include <cassert>
#include <limits>
#include <locale>
#ifndef TARGET_HEADER
 #define TARGET_HEADER "HyphaDisplayNumber.h"
#endif
#include TARGET_HEADER
int main() {
 bool ok=true;
 for(auto loc:{"de_DE.UTF-8","tr_TR.UTF-8"}) {
   assert(std::setlocale(LC_ALL,loc));
   std::locale::global(std::locale(loc));
   auto zero=hypha::display_number::fixed(-0.0001,2);
   auto signedValue=hypha::display_number::fixed(-14.0,1);
   std::printf("%s zero=%s signed=%s\n",loc,zero.toRawUTF8(),signedValue.toRawUTF8());
   assert(juce::String("-14.5").getDoubleValue()==-14.5);
   ok = ok && zero=="0.00" && signedValue==juce::String::fromUTF8("\xe2\x88\x92" "14.0") && hypha::display_number::fixed(14.501,0)=="15";  // B-12641: 0 digits is a whole number
   auto n=juce::String(14.5,1);
   std::printf("%s numeric raw=%s parse=%g\n",loc,n.toRawUTF8(),n.getDoubleValue());
   std::printf("%s OBSERVED JUCE with C++ global locale\n",loc);
 }
 return ok?0:1;
}
