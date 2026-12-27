#include "../../juce_shell/tools/app_compare_mac/HelperCaptureQueue.h"
#include "../../juce_shell/tools/app_compare_mac/TapWireAdapter.h"
#include "../../juce_shell/src/app_compare/AppCompareRefBlockReader.h"
#include "../../juce_shell/src/app_compare/PostAppWinDirectPolicy.h"
#include <vector>
#include <complex>
#include <iostream>
#include <iomanip>
#include <limits>
using namespace hypha::app_compare;
using namespace hypha::app_compare::mac;
namespace wire=kirin::app_compare::wire;
constexpr double pi=3.14159265358979323846;
static float signal(int mode,int sr,int i,int c,int channels){
 double base=0.5*std::sin(2*pi*(mode==4?10000:mode==5?19000:997)*i/sr);
 if(channels==2){if(mode==1&&c==1)return 0;if(mode==2&&c==0)return 0;if(mode==3&&c==1)base=-base;}
 return float(base);
}
int main(){
 int pass=0,fail=0;
 auto row=[&](std::string name,double expected,double actual,double tol,bool ok){(ok?pass:fail)++;std::cout<<name<<'\t'<<std::setprecision(12)<<expected<<'\t'<<actual<<'\t'<<tol<<'\t'<<(ok?"PASS":"FAIL")<<'\n';};
 const wire::Identity id{17,19,7,1};
 for(int rate:{44100,48000,96000})for(int ch:{1,2})for(int mode=0;mode<6;++mode)for(int block:{17,512,4096}){
  HelperCaptureQueue<> q;bool ok=q.prepare();
  auto receiver=std::make_unique<RefBlockReader::Capture>();
  ok &= receiver->armQuiescent({id,unsigned(rate),1,ch==1?wire::Layout::mono:wire::Layout::stereoLR,200000000,true});
  RefBlockReader reader(true);
  TapWireAdapter encoder{id,1,1,1};
  std::array<uint8_t,TapWireAdapter::maxPacketBytes> packet{};
  std::vector<float> original,observed;
  constexpr int n=4200;
  for(int start=0;start<n&&ok;start+=block){
   int frames=std::min(block,n-start);std::vector<float> pcm;
   for(int i=0;i<frames;i++)for(int c=0;c<ch;c++)pcm.push_back(signal(mode,rate,start+i,c,ch));
   auto stamp=5000000000ull+uint64_t(start)*1000000000ull/rate;
   ok &= q.push({unsigned(rate),unsigned(ch)},pcm.data(),unsigned(frames),stamp);
   const auto* front=q.front();if(!front){ok=false;break;}
   auto bytes=encoder.encode({front->format,front->pcm.data(),front->frames,front->ticks,id.generation},packet.data(),packet.size());
   auto now=stamp+uint64_t(frames)*1000000000ull/rate+1000000;
   ok &= bytes>0 && receiver->submit(packet.data(),bytes,now) && reader.assemble(*receiver,frames,ch,now);
   if(ok)for(int i=0;i<frames*ch;++i)observed.push_back(reader.sample(i));
   original.insert(original.end(),pcm.begin(),pcm.end());q.pop();
  }
  auto key=std::to_string(rate)+"/"+std::to_string(ch)+"/"+std::to_string(mode)+"/"+std::to_string(block);
  ok &= observed.size()==original.size();
  row(key+"/wire-bits",0,ok?std::memcmp(original.data(),observed.data(),original.size()*4):999,0,ok&&std::memcmp(original.data(),observed.data(),original.size()*4)==0);
  for(int c=0;c<ch&&ok;++c){
   double x=0,y=0;for(int i=c;i<int(original.size());i+=ch){x+=double(original[i])*original[i];y+=double(observed[i])*observed[i];}
   double delta=x>0?10*std::log10(y/x):y;
   row(key+"/level-"+std::to_string(c),0,delta,.01,std::abs(delta)<=.01);
  }
 }
 for(int ch:{1,2})for(unsigned rate:{0u,22050u,88200u,192000u}){
  HelperCaptureQueue<> q;q.prepare();float x[4]={.5f,-.25f,0,0};
  bool got=q.push({rate,unsigned(ch)},x,2,1);
  row("unsupported/"+std::to_string(rate)+"/"+std::to_string(ch),0,got,0,!got&&q.front()==nullptr);
 }
 for(int ch:{1,2}){
  HelperCaptureQueue<> q;q.prepare();float x[4]={.5f,0,0,0};
  bool got=q.push({48000,unsigned(ch)},x,2,0);
  row("no-timestamp/"+std::to_string(ch),0,got,0,!got&&q.front()==nullptr);
 }
 for(float level:{.0001f,.001f,.01f,.1f,.25f,.5f,1.f})for(int sign:{-1,1}){
  float desired[2]={.5f*sign,.25f*sign};float source[2]={desired[0]*level,desired[1]*level}, dest[2]={};
  float factor=win_direct::inverse(level,false,100,100);
  factor=win_direct::safePacketFactor(reinterpret_cast<const unsigned char*>(source),1,factor);
  bool ok=win_direct::correct(reinterpret_cast<unsigned char*>(dest),reinterpret_cast<const unsigned char*>(source),1,factor);
  double err=20*std::log10(std::abs(double(dest[0])/desired[0]));
  row("windows-verified-factor/"+std::to_string(level)+"/"+std::to_string(sign),0,err,.01,ok&&std::abs(err)<.01);
 }
 // Source/host clocks: a deterministic 30 s event schedule. No actual clock or device changed.
 for(int rate:{44100,48000,96000})for(int ppm:{-200,-50,50,200}){
  auto receiver=std::make_unique<RefBlockReader::Capture>();
  bool ok=receiver->armQuiescent({id,unsigned(rate),1,wire::Layout::mono,200000000,true});
  RefBlockReader reader(true); TapWireAdapter encoder{id,1,1,1};
  std::array<uint8_t,TapWireAdapter::maxPacketBytes> packet{}; constexpr int n=256;
  std::array<float,n> pcm{}; int source=0, rendered=0, under=0, refused=0, jumps=0; float last=0; double maxJump=0;
  const auto srcTime=[&](int frame){return 5000000000ull+uint64_t(double(frame)*1e9/(rate*(1+ppm*1e-6)));};
  for(int host=0; host<30*rate;host+=n){
   const auto now=5000000000ull+4000000ull+uint64_t(double(host+n)*1e9/rate);
   while(srcTime(source+n)<=now){
    for(int i=0;i<n;++i) pcm[i]=signal(0,rate,source+i,0,1);
    auto bytes=encoder.encode({{unsigned(rate),1},pcm.data(),n,srcTime(source),id.generation},packet.data(),packet.size());
    if(!bytes||!receiver->submit(packet.data(),bytes,now)) ++refused;
    source+=n;
   }
   if(!reader.assemble(*receiver,n,1,now)){++under;continue;}
   float first=reader.sample(0); if(rendered){ double jump=std::abs(double(first)-last); maxJump=std::max(maxJump,jump); if(jump>0.5*2*pi*997/rate+1e-6)++jumps; }
   last=reader.sample(n-1);rendered+=n;
  }
  std::string k="clock/"+std::to_string(rate)+"/"+std::to_string(ppm);
  row(k+"/refused",0,refused,0,ok&&refused==0);
  // Underflow remains an observation (not an allowed output) and may be nonzero for a slower source.
  row(k+"/underflow-observed",under,under,0,rendered>0);
  row(k+"/jump-over-adjacent-bound",0,jumps,0,jumps==0);
  row(k+"/max-adjacent-jump",0,maxJump,0.5*2*pi*997/rate+1e-6,maxJump<=0.5*2*pi*997/rate+1e-6);
 }
 for(int rate:{44100,48000,96000})for(int ms:{-1,0,1,20,100}){
  auto time=uint64_t(5000000000ll+int64_t(ms)*1000000);
  const uint64_t first=5000000000ull; float level=.25f;
  float src[2]={.125f,-.0625f}, dst[2]{};
  auto factor=win_direct::inverse(level,false,first,time);
  auto safe=win_direct::safePacketFactor(reinterpret_cast<const unsigned char*>(src),1,factor);
  bool ok=win_direct::correct(reinterpret_cast<unsigned char*>(dst),reinterpret_cast<const unsigned char*>(src),1,safe);
  row("volume/"+std::to_string(rate)+"/"+std::to_string(ms),ms<0?.125:.5,dst[0],0,ok&&dst[0]==(ms<0?.125f:.5f));
  auto verified=win_direct::observedCompensation(level,first,first+100000000,time,safe);
  row("volume-readback/"+std::to_string(rate)+"/"+std::to_string(ms),ms>=0,verified,0,verified==(ms>=0));
 }
 // Two synthetic source streams are measured separately. No native apps launched.
 for(int rate:{44100,48000,96000}){
  const wire::Identity id2{23,29,8,1};
  auto r1=std::make_unique<RefBlockReader::Capture>(); auto r2=std::make_unique<RefBlockReader::Capture>();
  bool ok=r1->armQuiescent({id,unsigned(rate),1,wire::Layout::mono,200000000,true})&&r2->armQuiescent({id2,unsigned(rate),1,wire::Layout::mono,200000000,true});
  TapWireAdapter a{id,1,1,1}, b{id2,1,1,1}; RefBlockReader ra,rb;
  std::array<float,256> p1{},p2{}; for(int i=0;i<256;++i){p1[i]=signal(0,rate,i,0,1);p2[i]=signal(4,rate,i,0,1);}
  std::array<uint8_t,TapWireAdapter::maxPacketBytes> z1{},z2{};
  auto n1=a.encode({{unsigned(rate),1},p1.data(),256,5000000000ull,id.generation},z1.data(),z1.size());
  auto n2=b.encode({{unsigned(rate),1},p2.data(),256,5000000000ull,id2.generation},z2.data(),z2.size());
  ok &= n1&&n2&&r1->submit(z1.data(),n1,5010000000ull)&&r2->submit(z2.data(),n2,5010000000ull)&&ra.assemble(*r1,256,1,5010000000ull)&&rb.assemble(*r2,256,1,5010000000ull);
  int differences=0, distinct=0;for(int i=0;i<256&&ok;++i){differences+=(ra.sample(i)!=p1[i])+(rb.sample(i)!=p2[i]);distinct+=ra.sample(i)!=rb.sample(i);}
  row("two-explicit-streams/"+std::to_string(rate),0,differences,0,ok&&differences==0&&distinct>0);
 }
 std::cerr<<"pass="<<pass<<" fail="<<fail<<'\n';return fail?1:0;
}
