#ifdef HN_OLD
#include "host_window_legacy.h"
#else
#include "HyphaHostMeasurementWindow.h"
#endif
#include "host_silence_legacy.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <vector>
#ifdef __SSE__
#include <xmmintrin.h>
#endif
struct Buffer {
 int n, c;
 std::vector<std::vector<float>> pcm;
 int getNumChannels() const{return c;}
 int getNumSamples() const{return n;}
 const float* getReadPointer(int ch) const {return pcm[ch].data();}
};
int main(){
 int pass=0,fail=0;
 auto row=[&](const std::string& key,bool ok){(ok?pass:fail)++;std::cout<<key<<'\t'<<(ok?"PASS":"FAIL")<<'\n';};
 for(int sr:{44100,48000,88200,96000,176400,192000})for(int ch:{1,2})
 for(int block:{1,17,64,512,4096,0})for(int precision:{32,64})for(int ftz:{0,1}){
 #ifdef __SSE__
 const auto originalCSR=_mm_getcsr();
 _mm_setcsr(ftz?originalCSR|0x8040u:originalCSR&~0x8040u);
 #endif
 const int n=4200;
 Buffer b{n,ch,std::vector<std::vector<float>>(ch,std::vector<float>(n))};
 std::vector<float> want;
 bool unchanged=true;
 for(int i=0;i<n;i++)for(int c=0;c<ch;c++){
  const double val=(i%11==0)?std::pow(10.,-(150.+(i%171))/20.):std::sin((i+1)*.017+c)*.25;
  const float f=static_cast<float>(val);
  const double native=precision==64?std::nextafter(double(f),1.):double(f);
  const float observed=static_cast<float>(native);
  b.pcm[c][i]=observed;want.push_back(f);
  unchanged &= std::memcmp(&f,&observed,sizeof(float))==0;
 }
 auto original=b.pcm;std::vector<float> got;
 int pos=0, iter=0;
 while(pos<n){
  const int step=block?block:std::vector<int>{1,17,64,512,4096}[iter++%5];
  const int end=std::min(n,pos+step);
  std::vector<float> scratch((end-pos)*ch);
  unchanged &= hypha::copyHostMeasurementWindow(b,pos,end,end-pos,scratch.data(),scratch.size());
  got.insert(got.end(),scratch.begin(),scratch.end());pos=end;
 }
 row(std::to_string(sr)+"/"+std::to_string(ch)+"/"+std::to_string(block)+"/"+std::to_string(precision)+"/"+std::to_string(ftz)+"/bit-sequence",unchanged&&got.size()==want.size()&&std::memcmp(got.data(),want.data(),want.size()*4)==0&&b.pcm==original);
 #ifdef __SSE__
 _mm_setcsr(originalCSR);
 #endif
 }
 for(int c:{1,2})for(int db:{-150,-160,-180,-200,-240,-280,-320,-139,-100,24})for(int ftz:{0,1}){
 #ifdef __SSE__
 const auto originalCSR=_mm_getcsr(); _mm_setcsr(ftz?originalCSR|0x8040u:originalCSR&~0x8040u);
 #endif
 const float sample=static_cast<float>(std::pow(10.,db/20.));
 Buffer tiny{17,c,std::vector<std::vector<float>>(c,std::vector<float>(17,sample))};
 row("silence/"+std::to_string(c)+"/"+std::to_string(db)+"/"+std::to_string(ftz),hostSilence(tiny)==(db < -140));
 #ifdef __SSE__
 _mm_setcsr(originalCSR);
 #endif
 }
 for(int c:{1,2}){
  Buffer b{8,c,std::vector<std::vector<float>>(c,std::vector<float>(16,.25f))};
  for(int mode=0;mode<5;++mode){
   std::vector<float> scratch(32,-99.f);
   int start=0,end=8;std::uint64_t frames=8;std::size_t capacity=32;
   switch(mode){case 0:frames=7;break;case 1:end=9;frames=9;break;case 2:start=3;end=2;frames=0;break;case 3:frames=UINT64_MAX;end=0;break;case 4:capacity=1;break;}
   bool ok=hypha::copyHostMeasurementWindow(b,start,end,frames,scratch.data(),capacity);
   row("window-invalid/"+std::to_string(c)+"/"+std::to_string(mode),!ok&&std::all_of(scratch.begin(),scratch.end(),[](float x){return x==-99.f;}));
  }
  std::vector<float> scratch(8*c);
  row("empty/"+std::to_string(c),hypha::copyHostMeasurementWindow(b,8,8,0,nullptr,0));
  row("resume/"+std::to_string(c),hypha::copyHostMeasurementWindow(b,0,8,8,scratch.data(),scratch.size())&&scratch[0]==.25f);
 }
 std::cerr<<"pass="<<pass<<" fail="<<fail<<'\n';return fail?1:0;
}
