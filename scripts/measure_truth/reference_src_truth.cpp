#include "ReferenceVisualAudio.cpp"
#include <iostream>
#include <iomanip>
#include <complex>
#include <vector>
using namespace hypha::reference_audition;
struct ToneReader:juce::AudioFormatReader{
 double f; bool impulse=false, bad=false, readFailure=false;
 ToneReader(int rate,int ch,double freq){sampleRate=rate;numChannels=ch;lengthInSamples=rate*3;f=freq;}
 bool read(juce::AudioBuffer<float>*out,int start,int n,int64_t pos,bool,bool)override{
  if(readFailure)return false;
  for(int i=0;i<n;i++)for(int ch=0;ch<out->getNumChannels();ch++){
   auto p=pos+i; double v=0;
   if(p>=0&&p<lengthInSamples) v=impulse?(p==int64_t(sampleRate)? .5:0):f==0?.5:.5*std::sin(2*juce::MathConstants<double>::pi*f*p/sampleRate+(ch&&numChannels>1?.7:0));
   out->setSample(ch,start+i,bad&&i==0?std::numeric_limits<float>::quiet_NaN():float(v));
  }return true;
 }
};
int main(){
 int pass=0,fail=0;
 auto row=[&](std::string name,double expected,double actual,double tol,bool ok){(ok?pass:fail)++;std::cout<<name<<'\t'<<std::setprecision(12)<<expected<<'\t'<<actual<<'\t'<<tol<<'\t'<<(ok?"PASS":"FAIL")<<'\n';};
 for(int sr:{44100,48000,88200,96000,176400,192000})for(int hr:{44100,48000,88200,96000,176400,192000}) for(int ch:{1,2}){
  for(int frequency:{0,20,1000,10000,15000,19000,20000}){
   ToneReader rd(sr,ch,frequency);juce::AudioBuffer<float> out,scratch;
   int n=hr/10;bool ok=readReferenceVisualAudio(rd,hr,n,hr,ch,out,scratch);
   for(int c=0;c<ch;c++){
    std::complex<double> sum{};
    for(int i=0;i<n;i++)sum+=double(out.getSample(c,i))*std::exp(std::complex<double>(0,-2*juce::MathConstants<double>::pi*frequency*(hr+i)/hr));
    double gain=20*std::log10(std::abs(sum)*(frequency?2:1)/n/.5);
    auto key=std::to_string(sr)+"/"+std::to_string(hr)+"/"+std::to_string(ch)+"/"+std::to_string(frequency)+"/"+std::to_string(c);
    double tol=frequency==0?.001:frequency==20000&&(sr==44100||hr==44100)?.05:.01;
    row(key+"/gain",0,gain,tol,ok&&std::abs(gain)<=tol);
    if(frequency==0)continue;
    double phase=std::arg(sum)+juce::MathConstants<double>::pi/2-(c?.7:0);
    phase=std::remainder(phase,2*juce::MathConstants<double>::pi);
    row(key+"/phase",0,phase,1e-5,ok&&std::abs(phase)<1e-5);
   }
  }
  if(sr>hr){
   // Select an integer 100Hz bin at >=2 kHz beyond output Nyquist; alias is below Nyquist.
   for(int f:{hr-19000,hr-10000,hr-1000})if(f<sr/2 && f>hr/2){
    ToneReader rd(sr,ch,f);juce::AudioBuffer<float> out,scratch;int n=hr/10;
    bool ok=readReferenceVisualAudio(rd,hr,n,hr,ch,out,scratch);double energy=0;
    for(int i=0;i<n;i++)energy+=std::pow(double(out.getSample(0,i)),2);
    double db=20*std::log10(std::sqrt(2*energy/n)/.5);
    row(std::to_string(sr)+"/"+std::to_string(hr)+"/"+std::to_string(ch)+"/alias-"+std::to_string(f),-120,db,0,ok&&db<=-120);
   }
  }
  ToneReader rd(sr,ch,0);rd.impulse=true;juce::AudioBuffer<float> out,scratch;
  bool ok=readReferenceVisualAudio(rd,hr-64,129,hr,ch,out,scratch);
  int at=0;for(int i=1;i<129;i++)if(std::abs(out.getSample(0,i))>std::abs(out.getSample(0,at)))at=i;
  row(std::to_string(sr)+"/"+std::to_string(hr)+"/"+std::to_string(ch)+"/impulse-delay",64,at,0,ok&&at==64);
 }
 for(int sr:{44100,48000,88200,96000,176400,192000})for(int hr:{44100,48000,88200,96000,176400,192000}){
  ToneReader rd(sr,2,19000);juce::AudioBuffer<float> all,part1,part2,scratch;
  bool ok=readReferenceVisualAudio(rd,hr*2-257,513,hr,2,all,scratch)
    && readReferenceVisualAudio(rd,hr*2-257,257,hr,2,part1,scratch)
    && readReferenceVisualAudio(rd,hr*2,256,hr,2,part2,scratch);
  double maxDiff=0;for(int c=0;c<2;c++)for(int i=0;i<513;i++)maxDiff=std::max(maxDiff,std::abs(double(all.getSample(c,i))-(i<257?part1.getSample(c,i):part2.getSample(c,i-257))));
  row(std::to_string(sr)+"/"+std::to_string(hr)+"/page-seam",0,maxDiff,0,ok&&maxDiff==0);
  rd.bad=true;bool accepted=readReferenceVisualAudio(rd,hr,128,hr,2,all,scratch);
  row(std::to_string(sr)+"/"+std::to_string(hr)+"/nan-read",0,accepted,0,!accepted);
  rd.bad=false;rd.readFailure=true;accepted=readReferenceVisualAudio(rd,hr,128,hr,2,all,scratch);
  row(std::to_string(sr)+"/"+std::to_string(hr)+"/failed-read",0,accepted,0,!accepted);
 }
 for(int rate:{44100,48000,88200,96000,176400,192000}){
  ToneReader rd(rate,1,1000);juce::AudioBuffer<float> out,scratch;
  bool ok=readReferenceVisualAudio(rd,rate,128,rate,2,out,scratch);
  double maxDiff=0;for(int i=0;i<128;i++)maxDiff=std::max(maxDiff,std::abs(double(out.getSample(0,i))-out.getSample(1,i)));
  row(std::to_string(rate)+"/mono-duplicate",0,maxDiff,0,ok&&maxDiff==0);
  rd.lengthInSamples=0;ok=readReferenceVisualAudio(rd,0,128,rate,2,out,scratch);
  row(std::to_string(rate)+"/empty",0,ok,0,!ok);
  rd.lengthInSamples=rate;rd.numChannels=6;ok=readReferenceVisualAudio(rd,0,128,rate,2,out,scratch);
  row(std::to_string(rate)+"/6ch",0,ok,0,!ok);
  rd.numChannels=2;ok=readReferenceVisualAudio(rd,0,128,rate,1,out,scratch);
  row(std::to_string(rate)+"/stereo-to-mono",0,ok,0,!ok);
  rd.numChannels=1;ok=readReferenceVisualAudio(rd,0,rate+1,rate,1,out,scratch);
  row(std::to_string(rate)+"/overlong-page",0,ok,0,!ok);
 }
 std::cerr<<"pass="<<pass<<" fail="<<fail<<'\n';return fail?1:0;
}
