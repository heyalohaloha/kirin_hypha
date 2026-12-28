#include <juce_core/juce_core.h>
#include <locale>
#include <clocale>
#include <cstdio>
#include <HyphaDisplayNumber.h>
namespace hypha::i18n {
enum class Language {english, japanese};
Language selected = Language::english;
Language current(){return selected;}
juce::String tr(const char* text){return text;}
}
namespace i18n = hypha::i18n;
struct Values {double low,high,value; unsigned qualifier;};
struct NativeResult {unsigned qualifier; double levels[3][4];};
enum class MatchFailure {none, transport};
struct MatchPlan {MatchFailure failure; bool generationBound, proofBound, wholeOwnerBound; double measuredSeconds;};
#include "readout-exact-functions.h"
int main(){
 bool ok=true;
 for(auto loc:{"C","de_DE.UTF-8","tr_TR.UTF-8","fr_FR.UTF-8","de_DE.UTF-8"}){
  if(!std::setlocale(LC_ALL,loc))return 2;
  std::locale::global(loc[0]=='C'?std::locale::classic():std::locale(loc));
  const Values a{-2.25,2.25,1.25,3}, n{-2.25,2.25,-0.0,3}, m{-2.25,2.25,1.25,0};
  NativeResult p{2,{{-90.25,-88.25,1500.,0.},{0.,0.125,1.25,2.25},{1.25,2.25,3.25,4.25}}};
  unsigned good=0; auto check=[&](juce::String got,const char* wanted){const auto want=juce::String::fromUTF8(wanted);good+=got==want; if(got!=want)std::printf("got [%s] expected [%s]\n",got.toRawUTF8(),want.toRawUTF8());};
  check(label_0(a,false,false,false,""),"1.25 dB");
  check(label_0(a,true,false,false,""),"-2.25 ... 2.25 dB");
  check(label_1(n,false,false,false,""),"-0.000 dB");
  check(label_1(m,false,false,false,""),"");
  check(label_2(a,false,true,false," LU"),"-2.25 ... 2.25 LU");
  check(distortionLabel(p),"THD -90.25 ... -88.25 dB / 1.50 kHz");
  check(ceilingHundredthText(0.124),"0.13");
  check(floorText(-120.616),u8"≤ -120.6 dB (limit)");
  check(floorText(0.0),"below the measurement limit");
  check(alignedText(0.125,true),"A 0.12 ms aligned");
  check(offsetText(-60,48000,false),"PRE 1.25 ms early");
  check(matchMeasuredDetail({MatchFailure::none,true,true,true,12.5})," / ALL PLAYED: 12.5 s measured");
  check(matchMeasuredDetail({MatchFailure::transport,true,true,true,12.5}),"");
  check(signedDb(-2.25),"-2.25 dB");
  check(hypha::display_number::fixed(-0.0,2),"0.00");
  std::printf("%s readout paths %u/15\n",loc,good);
  ok=ok&&good==15;
 }
 return ok?0:1;
}
