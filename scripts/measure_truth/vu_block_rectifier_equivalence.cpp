#include "HyphaVuRectifier.h"
#include <array>
#include <iostream>
#include <cmath>
int main(){int fail=0,n=0;double maxerr=0;for(int rate:{44100,48000,88200,96000,176400,192000}){
 for(int block:{1,7,64,128,512}){
  hypha::hybrid_vu::RectifierBlock a;a.prepare(rate,block);
  std::array<hypha::hybrid_vu::Rectifier,2>b;for(auto&x:b)x.prepare(rate);
  std::array<float,1024> data{};
  for(int r=0;r<100;r++){if(r==47){a.reset();for(auto&x:b)x.reset();}
   for(int i=0;i<block*2;i++)data[i]=float(.5*std::sin(.131*(r*block*2+i))+.1*std::cos(.347*(r*block*2+i)));
   a.feed(data.data(),block,2,2);
   for(int i=0;i<block;i++)for(int ch=0;ch<2;ch++){double e=std::abs(a.at(i,ch)-b[ch].push(data[2*i+ch]));maxerr=std::max(e,maxerr);fail+=e>2e-6;n++;}
  }
 }
}std::cout<<n<<" checks max abs="<<maxerr<<" failures="<<fail<<'\n';return fail!=0;}
