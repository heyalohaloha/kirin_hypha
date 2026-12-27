#include "ReferenceVisualAudio.cpp"
#include <fstream>
#include <string>
using namespace hypha::reference_audition;
struct FixtureReader:juce::AudioFormatReader{
 int kind; bool safeSquare=false;
 FixtureReader(int rate,int type,bool safe=false){safeSquare=safe;sampleRate=rate;numChannels=1;lengthInSamples=rate/50;kind=type;}
 float value(int64_t p)const{
  if(p<0||p>=lengthInSamples)return 0;
  if(kind==0)return p==lengthInSamples/2?.5f:0;
  if(kind==1)return (safeSquare?.25f:.999f)*(std::sin(2*juce::MathConstants<double>::pi*1000*p/sampleRate)>=0?1.f:-1.f);
  return .5f*float(std::sin(2*juce::MathConstants<double>::pi*19000*p/sampleRate));
 }
 bool read(juce::AudioBuffer<float>*out,int start,int n,int64_t pos,bool,bool)override{
  for(int i=0;i<n;i++)out->setSample(0,start+i,value(pos+i));return true;
 }
};
int main(int argc,char**argv){
 if(argc!=2&&argc!=3)return 2;
 for(int sr:{44100,48000,88200,96000,176400,192000})for(int hr:{44100,48000,88200,96000,176400,192000})if(sr!=hr)for(int kind=0;kind<3;++kind){
  FixtureReader rd(sr,kind,argc==3);juce::AudioBuffer<float> out,scratch;int n=(rd.lengthInSamples*hr+sr-1)/sr;
  if(!readReferenceVisualAudio(rd,0,n,hr,1,out,scratch))return 1;
  std::string base=std::string(argv[1])+"/"+std::to_string(sr)+"-"+std::to_string(hr)+"-"+std::to_string(kind);
  std::ofstream original(base+"-source.f32",std::ios::binary),converted(base+"-converted.f32",std::ios::binary);
  for(int i=0;i<rd.lengthInSamples;++i){float v=rd.value(i);original.write(reinterpret_cast<const char*>(&v),4);}
  for(int i=0;i<n;++i){float v=out.getSample(0,i);converted.write(reinterpret_cast<const char*>(&v),4);}
 }
}
