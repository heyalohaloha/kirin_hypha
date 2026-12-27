#include <juce_core/juce_core.h>
#include <climits>
#include <locale>
#include <clocale>
#include <cstdio>
#ifndef OLD
#include "HyphaJsonText.h"
#endif
#include "PostAppWinDirectPolicy.h"
#include "journal-selected.h"
int main(){
 using namespace hypha::app_compare::direct;
 const auto identifier=juce::String::fromUTF8(u8"TEST 日本 🎚");
 const Records row={{ {identifier,"test-only 1"}, {103,141}, {104,155}, {0.425f,0} },
                    { {identifier,"test-only 2"}, {204,155}, {205,160}, {1.0f,0} }};
 std::locale::global(std::locale::classic());std::setlocale(LC_ALL,"C");
 const auto existing=encode(row);
 bool ok=true;
 for(auto loc:{"C","de_DE.UTF-8","tr_TR.UTF-8","fr_FR.UTF-8","de_DE.UTF-8"}){
   if(!std::setlocale(LC_ALL,loc))return 2;
   std::locale::global(loc[0]=='C'?std::locale::classic():std::locale(loc));
   Records prior,newRecords;
   const auto now=encode(row);
   const bool oldResult=decode(existing,prior);
   const bool fresh=decode(now,newRecords);
   const bool stable=now==existing;
   std::printf("%s actual journal classic bytes same=%d old-decode=%d new-decode=%d old-held-records=%zu\n",loc,stable,oldResult,fresh,prior.size());
   ok=ok&&oldResult&&fresh&&stable&&prior.size()==2&&newRecords.size()==2;
 }
 return ok?0:1;
}
