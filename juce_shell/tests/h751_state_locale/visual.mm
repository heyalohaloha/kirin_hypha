#include "ReferenceVisualPreferences.h"
#include <clocale>
#include <locale>
#include <cstdio>
using hypha::reference_audition::VisualViewChoice;
static bool use(const char* name) {
 if(!std::setlocale(LC_ALL,name))return false;
 std::locale::global(name[0]=='C'?std::locale::classic():std::locale(name));
 return true;
}
int main(){
 const auto source=juce::String::repeatedString("a",64);
 const VisualViewChoice value{source,1.25,12.5,false,true};
 bool full=true;
 for(auto w:{"C","de_DE.UTF-8","tr_TR.UTF-8","fr_FR.UTF-8","de_DE.UTF-8"}){
  if(!use(w))return 2;
  juce::XmlElement root("Kirin");
  value.write(root);
  const auto wire=root.toString();
  const auto* state=root.getChildByName("View");
  const bool canonical=state->getStringAttribute("start")=="1.25"&&state->getStringAttribute("end")=="12.5";
  unsigned matrix=0,old=0,negative=0;
  for(auto r:{"C","de_DE.UTF-8","tr_TR.UTF-8","fr_FR.UTF-8"}){
   if(!use(r))return 2;
   auto recreated=juce::XmlDocument::parse(wire);
   if(!recreated)return 3;
   const auto next=VisualViewChoice::read(*recreated);
   matrix+=next.valid()&&next.start==value.start&&next.end==value.end&&next.follow==value.follow&&next.crest==value.crest;
   auto* v=recreated->getChildByName("View");
   v->setAttribute("start","1,250000000000000");v->setAttribute("end","12,50000000000000");
   const auto legacy=VisualViewChoice::read(*recreated);
   old+=legacy.valid()&&legacy.start==1.25&&legacy.end==12.5;
   for(auto good:{"1,","1,2,3","0x1","1e-999","1junk","1,2.3","", "NaN","-1","0.130e+","1e999"}){
     v->setAttribute("start",good);v->setAttribute("end","12.5");
     negative+=!VisualViewChoice::read(*recreated).valid();
   }
   v->removeAttribute("start");negative+=!VisualViewChoice::read(*recreated).valid();
   v->setAttribute("start","0.0");v->setAttribute("end","12.5");
   if(!VisualViewChoice::read(*recreated).valid())return 4;
  }
  std::printf("%s classic bytes=%d save-read=%u/4 old comma=%u/4 reject missing/malformed=%u/48\n",w,canonical,matrix,old,negative);
  full=full&&canonical&&matrix==4&&old==4&&negative==48;
 }
 return full?0:1;
}
