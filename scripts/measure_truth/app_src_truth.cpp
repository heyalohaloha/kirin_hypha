#define main existing_app_rate_converter_suite
#include "../../juce_shell/tests/PostAppRateConverterTest.cpp"
#undef main
#include <complex>
#include <iomanip>
#include <iostream>
int main(){
 auto lookAhead=[](const PostAppRateConverter& c){
 #ifdef HN_APP_OLD
 (void)c;return 16;
 #else
 return c.lookAheadFrames();
 #endif
 };
 int pass=0,fail=0;
 auto row=[&](std::string name,double expected,double actual,double tol,bool ok){(ok?pass:fail)++;std::cout<<name<<'\t'<<std::setprecision(12)<<expected<<'\t'<<actual<<'\t'<<tol<<'\t'<<(ok?"PASS":"FAIL")<<'\n';};
 for(unsigned sr:{44100u,48000u,96000u})for(unsigned hr:{44100u,48000u,96000u})if(sr!=hr)
 for(int freq:{1000,10000,15000,19000,20000,int(hr)-19000,int(hr)-10000,int(hr)-1000}){
  if(freq<=0||freq>=int(sr)/2)continue;
  bool alias=freq>int(hr)/2;
  if(alias&&sr<hr)continue;
  if(!alias&&freq>20000)continue;
  PostAppRateConverter c;
  bool ok=c.configure(sr,hr,2);
  std::vector<float> pcm;
  uint64_t frame=0,seq=1;
  for(;frame<sr/2;frame+=512,++seq){
   const auto capture=startNs+frame*1000000000ull/sr;
   auto packet=helperPacket(sr,2,seq,frame,512,freq,capture);
   ok &= c.push(decoded(packet),arrival(capture,512,sr),maxAge,1,[&](const uint8_t*b,size_t n){
    wire::Audio o{};if(wire::decodeAudio(b,n,o)!=wire::Error::none)return false;
    if(o.firstFrame!=pcm.size())return false;
    for(unsigned i=0;i<o.frames;++i){float v;uint32_t bits=wire::load32(o.pcm+i*8);std::memcpy(&v,&bits,4);pcm.push_back(v);}
    return true;});
   if(!ok)break;
  }
  int start=hr/10,n=hr/10;
  std::complex<double> sum{};double energy=0;
  if(pcm.size()<size_t(start+n))ok=false;
  if(ok)for(int i=0;i<n;++i){double v=pcm[start+i];energy+=v*v;sum+=v*std::exp(std::complex<double>(0,-tau*freq*(start+i)/hr));}
  double db=20*std::log10(std::max(1e-30,std::sqrt(2*energy/n)/.5));
  auto name=std::to_string(sr)+"/"+std::to_string(hr)+"/"+std::to_string(freq);
  double tol=freq==20000&&(sr==44100||hr==44100)?.05:.01;
  row(name+(alias?"/alias":"/gain"),alias?-120:0,db,alias?0:tol,ok&&(alias?db<-120:std::abs(db)<=tol));
  if(!alias){double phase=std::remainder(std::arg(sum)+tau/4,tau);row(name+"/phase",0,phase,1e-5,ok&&std::abs(phase)<1e-5);}
  row(name+"/lookahead-ms",1.2,double(lookAhead(c))*1000/sr,0,lookAhead(c)*1000.0/sr<=1.2);
 }
 std::cerr<<"pass="<<pass<<" fail="<<fail<<'\n';return fail?1:0;
}
