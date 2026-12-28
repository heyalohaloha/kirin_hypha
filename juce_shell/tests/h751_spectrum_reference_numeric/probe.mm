#include <juce_core/juce_core.h>
#include <clocale>
#include <locale>
#include <cmath>
#include <cstdio>
#include <HyphaDisplayNumber.h>
#include <HyphaDisplayDecimal.h>
#include "labels.h"
int main() {
 bool all=true;
 for(auto loc:{"C","de_DE.UTF-8","tr_TR.UTF-8","fr_FR.UTF-8","de_DE.UTF-8"}){
   if(!std::setlocale(LC_ALL,loc)) return 2;
   std::locale::global(loc[0]=='C'?std::locale::classic():std::locale(loc));
   unsigned n=0;
   auto eq=[&](juce::String got,const char* wanted){const auto target=juce::String::fromUTF8(wanted); n+=got==target;};
   eq(hypha::spectrum_axes::axisFrequencyText(550.f),"550");
   eq(hypha::spectrum_axes::axisFrequencyText(1000.f),"1k");
   eq(hypha::spectrum_axes::axisFrequencyText(1250.f),"1.2k");
   eq(hypha::reference_ui::gainText(-1.55),u8"−1.6");
   eq(hypha::reference_ui::gainText(-0.04),"+0.0");
   eq(hypha::reference_ui::gainText(3.24),"+3.2");
   eq(hypha::reference_ui::followOffsetText(-1.25),"-1.25 s");
   eq(hypha::reference_ui::followOffsetText(1.25),"+1.25 s");
   eq(hypha::reference_ui::followOffsetText(-0.001),"0.00 s");
   eq(hypha::reference_ui::lowerAOfferAction(-2.5),"LOWER A 2.5 dB");
   eq(slopeLabel(3.0),"3"); eq(slopeLabel(3.1),"3.1");
   eq(magnitudeLabel(5.5),"-2.75");
   std::printf("%s spectrum/reference labels %u/13\n",loc,n);
   all=all&&n==13;
 }
 return all?0:1;
}
