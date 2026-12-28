#include "HyphaSpectrumPeaks.h"
#include <fstream>
#include <iostream>
#include <array>
#include <cmath>
int main(int argc,char**argv){
 std::ifstream f(argv[1],std::ios::binary); std::array<float,517>a{};int count=0,fail=0,multiple=0,pairFail=0;
 while(f.read(reinterpret_cast<char*>(a.data()),sizeof(a))){
#ifdef OLD
 auto p=hypha::spectrum_peaks::find(a.data()+5,a.data()+261,256);
#else
 auto p=hypha::spectrum_peaks::find(a.data()+5,a.data()+261,256,16384.f/48000.f);
#endif
 double hz=a[1],pair=a[2];auto correct=[&](double target,double db){for(unsigned i=0;i<p.count;i++)if(std::abs(p.found[i].hz-target)<=std::max(.25,target*(std::pow(2.,10./1200.)-1.))&&std::abs(p.found[i].level-db)<=.5)return true;return false;};
 bool one=pair==0,gate=one?(hz>=21&&hz<=293):pair-hz>=12&&pair/hz>=1.06;
 auto pairCorrect=[&](double target){for(unsigned i=0;i<p.count;i++)if(std::abs(p.found[i].hz-target)<=.6)return true;return false;};
 bool ok=one?(p.count==1&&correct(hz,20*std::log10(.25))):(p.count==2&&pairCorrect(hz)&&pairCorrect(pair));
 if(one){fail+=gate&&!ok;multiple+=p.count>1;}else pairFail+=gate&&!ok;
 count++;std::cout<<a[0]<<'\t'<<hz<<'\t'<<pair<<'\t'<<a[3]<<'\t'<<a[4]<<'\t'<<p.count<<'\t'<<p.found[0].hz<<'\t'<<p.found[0].level<<'\t'<<p.found[1].hz<<'\t'<<p.found[1].level<<'\t'<<gate<<'\t'<<ok<<'\n';
 }
 std::cerr<<"rows="<<count<<" fail="<<fail<<" multiple="<<multiple<<" pairFail="<<pairFail<<'\n';return fail||multiple||pairFail;
}
