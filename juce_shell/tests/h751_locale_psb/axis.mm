#include <juce_core/juce_core.h>
#include <locale>
#include <clocale>
#include <cstdio>
#include "HyphaDisplayNumber.h"
#include "psb-code.h"
int main() {
 using namespace hypha::psb_painter;
 bool ok=true;
 for(auto loc:{"C","de_DE.UTF-8","tr_TR.UTF-8","fr_FR.UTF-8","de_DE.UTF-8"}) {
   if(!std::setlocale(LC_ALL,loc)) return 2;
   std::locale::global(loc[0]=='C' ? std::locale::classic() : std::locale(loc));
   auto a=label(0.10f),b=label(0.02f),c=label(1.f);
   const bool pass=a=="10"&&b=="2"&&c=="100";
   std::printf("%s [%s] [%s] [%s] %s\n",loc,a.toRawUTF8(),b.toRawUTF8(),c.toRawUTF8(),pass?"pass":"fail");
   ok=ok&&pass;
 }
 return ok?0:1;
}
