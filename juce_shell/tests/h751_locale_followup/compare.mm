#include <juce_core/juce_core.h>
#include <cmath>
#include <locale>
#include <clocale>
#include <cstdio>
#include "HyphaDisplayNumber.h"
#include "a-functions.h"
int main() {
 using namespace hypha::reference_ui;
 bool ok=true;
 for(auto loc:{"de_DE.UTF-8","tr_TR.UTF-8"}) {
  if(!std::setlocale(LC_ALL,loc))return 2;
  std::locale::global(std::locale(loc));
  auto a=compareA({-14.0,-15.5},1," LU",AWords::loudness,'C');
  auto b=compareBand({-15.5,-14.0});
  auto end=compareA({-14.01,-14.0},1," LU",AWords::loudness,'C');
  const auto pass=a.number=="1.5" && a.number.getDoubleValue()==1.5 && a.word=="LOUDER" && b.number=="1.5" && b.word=="LESS" && end.same();
  std::printf("%s a=%s parsed=%.2f b=%s %s\n",loc,a.number.toRawUTF8(),a.number.getDoubleValue(),b.number.toRawUTF8(),pass?"expected":"changed");
  ok=ok&&pass;
 }
 return ok?0:1;
}
