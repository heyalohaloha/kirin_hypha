#include <ReferenceMeasuredTarget.h>
#include <clocale>
#include <locale>
#include <cstdio>
static bool locale(const char* n) {
 if(!std::setlocale(LC_ALL,n))return false;
 std::locale::global(n[0]=='C'?std::locale::classic():std::locale(n)); return true;
}
int main(int argc,char**argv){
 if(argc<3)return 2;
 using T=hypha::reference_audition::MeasuredTarget;
 T t;t.id="target-123a";t.name=juce::String::fromUTF8(u8"試験 🎵");t.integrated=-14.5;t.maximumTruePeak=-1.25;t.duration=12.5;
 t.spectrum.p10Db.assign(64,-90.25f);t.spectrum.medianDb.assign(64,-77.5f);t.spectrum.p90Db.assign(64,-65.25f);
 t.spectrum.balanceDb={-25.75,-37.5,-44.25,-55.5};
 const auto file=juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
 if(juce::String(argv[1])=="write"){
   if(!locale("de_DE.UTF-8"))return 2;
   juce::XmlElement root ("Kirin"); t.write(root);
   if(!root.getChildByName("Target"))return 3;
   std::printf("legacy file numeric XML duration=%s\n",root.getChildByName("Target")->getStringAttribute("duration").toRawUTF8());
   return file.replaceWithText(root.toString(),false,false,"\n")?0:4;
 }
 auto root=juce::XmlDocument::parse(file);
 if(!root||!root->getChildByName("Target"))return 4;
 unsigned passed=0;
 for(auto n:{"C","de_DE.UTF-8","tr_TR.UTF-8","fr_FR.UTF-8"}){
   if(!locale(n))return 2;
   const T read=T::read(*root->getChildByName("Target"));
   const auto same=read.valid()&&read.duration==t.duration&&read.maximumTruePeak==t.maximumTruePeak
          &&read.integrated==t.integrated&&read.spectrum.p10Db==t.spectrum.p10Db&&read.spectrum.balanceDb==t.spectrum.balanceDb;
   std::printf("%s restored valid=%d exact=%d\n",n,read.valid(),same);
   passed+=same;
 }
 return passed==4?0:1;
}
