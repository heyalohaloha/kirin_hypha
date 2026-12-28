#include "HyphaAttackV2Clock.h"
#include <iostream>
#include <cmath>
#include <iomanip>
using namespace hypha::attack_v2;
int main(){int fail=0;std::cout<<"metric\tfixture\trate\tblock\texpected\tproduct\ttolerance\tstatus\tscope\n";
auto row=[&](const char*name,int rate,int hz,long long want,long long got){bool ok=std::abs(want-got)<=1;fail+=!ok;std::cout<<"ATTACK viewport\t"<<name<<'\t'<<rate<<'\t'<<hz<<'\t'<<want<<'\t'<<got<<"\t1 sample\t"<<(ok?"PASS":"OUT")<<"\tactual UI viewport helper, not wave/history render\n";};
for(int rate:{44100,48000,88200,96000,176400,192000})for(int hz:{30,60,120}){
 ViewportClock c;c.configure(150,250);long long anchor=10LL*rate-(150LL*rate/1000);c.observe(10LL*rate,rate,0,true,true);row("initial 150ms behind",rate,hz,anchor,c.position());
 for(int frame=1;frame<=hz;frame++){
  double now=1000.*frame/hz;auto ceiling=10LL*rate+static_cast<long long>(rate*now/1000);c.observe(ceiling,rate,now,true,true);c.tick(now);
  auto wanted=anchor+static_cast<long long>(rate*now/1000);row("same elapsed time",rate,hz,wanted,c.position());
 }
 auto last=c.ceiling();c.tick(3000);row("stalled cannot exceed last fact",rate,hz,last,c.position());
 c.observe(3LL*rate,rate,4000,true,true);row("seek new lineage",rate,hz,3LL*rate-(150LL*rate/1000),c.position());
}
return fail?1:0;}
#ifdef HN_STANDALONE_GEOMETRY
namespace juce {
Colour::Colour(uint32 col) noexcept : argb(static_cast<uint8>((col>>24)&255),static_cast<uint8>((col>>16)&255),static_cast<uint8>((col>>8)&255),static_cast<uint8>(col&255)) {}
void logAssertion(const char*, int) noexcept { std::abort(); }
bool juce_isRunningUnderDebugger() noexcept { return false; }
}
#endif
