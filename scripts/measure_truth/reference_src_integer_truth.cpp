#include "HyphaHighQualitySrcKernel.h"
#include <iostream>
#include <iomanip>
#include <cstdint>
int main(){
 int pass=0,fail=0,oldFail=0;
 for(int sr:{44100,48000,88200,96000,176400,192000})for(int hr:{44100,48000,88200,96000,176400,192000})
 for(std::int64_t n:{1ll,2ll,17ll,4095ll,4096ll,100003ll,std::int64_t(10800)*192000+17,9007199254740993ll}){
  const __int128 numerator=__int128(n)*hr;
  const auto expected=std::int64_t((numerator+sr-1)/sr);
  const auto old=std::int64_t((2*numerator+sr)/(2*sr)); // legacy selection nearest
  const auto got=hypha::high_quality_src::outputSample(n,sr,hr);
  bool ok=got==expected&&hypha::high_quality_src::nearestOutputSample(n,sr,hr)==old;oldFail+=old!=expected;(ok?pass:fail)++;
  std::cout<<sr<<'/'<<hr<<'/'<<n<<'\t'<<expected<<'\t'<<old<<'\t'<<got<<'\t'<<(ok?"PASS":"FAIL")<<'\n';
 }
 std::cerr<<"pass="<<pass<<" fail="<<fail<<" old-nearest-out="<<oldFail<<'\n';return fail?1:0;
}
