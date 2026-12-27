// Synthetic, no UI/device/storage. Equal-height peaks have canonical ascending Hz.
#include "HyphaSpectrumPeaks.h"
#include <array>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <vector>
using hypha::spectrum_peaks::find;
static unsigned bits(float f){unsigned b;std::memcpy(&b,&f,sizeof b);return b;}
int main(){
 int failed=0;
 for(int n=4;n<=35;++n)for(int phase=0;phase<8;++phase){
   std::vector<float> hz{10},level{-60},expected;
   // Each input multiply is rounded separately to binary32; no transcendental generator.
   float f=10;
   for(int k=1;k<=n;++k){
     f*=1.04f;hz.push_back(f);bool top=(k+phase)%4!=0;
     level.push_back(top?-20:-25);
     if(top&&expected.size()<3)expected.push_back(f);
     f*=1.04f;hz.push_back(f);level.push_back(-60);
   }
   if(expected.size()!=3)continue;
   std::array<unsigned,3> initial{};
   for(int repeat=0;repeat<5;++repeat){
     auto p=find(hz.data(),level.data(),hz.size());bool pass=p.count==3;
     for(int i=0;i<3;++i){const auto b=bits(p.found[i].hz); if(!repeat)initial[i]=b;
       pass=pass&&b==bits(expected[i])&&b==initial[i]&&p.found[i].level==-20;}
     std::cout<<n<<'\t'<<phase<<'\t'<<repeat<<'\t'<<std::hex<<bits(expected[0])<<','<<bits(expected[1])<<','<<bits(expected[2])<<'\t'<<bits(p.found[0].hz)<<','<<bits(p.found[1].hz)<<','<<bits(p.found[2].hz)<<std::dec<<'\t'<<(pass?"PASS":"FAIL")<<'\n';
     failed+=!pass;
   }
 }
 return failed?1:0;
}
