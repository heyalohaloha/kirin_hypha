#include <juce_core/juce_core.h>
#include <clocale>
#include <locale>
#include <cstdio>
#ifndef TARGET_HEADER
#define TARGET_HEADER "ReferenceMeasuredTarget.h"
#endif
#include TARGET_HEADER
int main(){
 using T=hypha::reference_audition::MeasuredTarget;
 bool ok=true;
 for(auto loc:{"de_DE.UTF-8","tr_TR.UTF-8"}){
  if(!std::setlocale(LC_ALL,loc))return 2;
  std::locale::global(std::locale(loc));
  T t;t.id="target-123a";t.name=juce::String::fromUTF8(u8"試験 🎵");t.integrated=-14.5;t.maximumTruePeak=-1.25;t.duration=12.5;
  t.spectrum.p10Db.assign(64,-90.25f);t.spectrum.medianDb.assign(64,-77.5f);t.spectrum.p90Db.assign(64,-65.25f);
  t.spectrum.balanceDb={-25.75,-37.5,-44.25,-55.5};
  juce::XmlElement root("Root"); t.write(root);
  auto* x=root.getChildByName("Target");if(x==nullptr)return 3;
  auto y=T::read(*x);
  const auto pass=y.valid() && y.id==t.id && y.name==t.name && y.integrated==t.integrated && y.duration==t.duration && y.maximumTruePeak==t.maximumTruePeak && y.spectrum.p10Db==t.spectrum.p10Db && y.spectrum.balanceDb==t.spectrum.balanceDb;
  std::printf("%s duration=%s %s\n",loc,x->getStringAttribute("duration").toRawUTF8(),pass?"exact saved/readback":"rejected or changed");
  ok=ok&&pass;
 }
 return ok?0:1;
}
