#include "ReferenceVisualAudio.cpp"
#include <chrono>
#include <iostream>
#include <iomanip>
#include <cstring>
using namespace hypha::reference_audition;
struct Reader:juce::AudioFormatReader{
 Reader(double r){sampleRate=r;numChannels=2;lengthInSamples=static_cast<std::int64_t>(r*600);}
 bool read(juce::AudioBuffer<float>*p,int s,int n,int64_t pos,bool,bool)override{
 for(int i=0;i<n;++i){auto j=pos+i;float v=j>=0&&j<lengthInSamples?float(.2*std::sin(2*3.14159265358979323846*997*j/sampleRate)):0; p->setSample(0,s+i,v);p->setSample(1,s+i,-v);}return true;}
};
int main(){
 auto sec=[](){return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();};
 for(auto source:{192000.,44056.,47952.,11024.,44056.25}){
  Reader rd(source);juce::AudioBuffer<float> p,s;const int rate=44100;
  hypha::high_quality_src::PhaseTable table;
  const auto start=sec();bool ok=true;int pages=source==192000.?10:2;
  for(int x=0;x<pages;++x){
 #ifdef HN_OWNED
  ok &= readReferenceVisualAudio(rd,int64_t(x)*rate,rate,rate,2,p,s,{},&table);
 #else
  ok &= readReferenceVisualAudio(rd,int64_t(x)*rate,rate,rate,2,p,s);
 #endif
  }
  double elapsed=sec()-start;
  std::cout<<std::setprecision(12)<<source<<'\t'<<pages<<'\t'<<elapsed<<'\t'<<(ok?"PASS":"FAIL");
 #ifdef HN_OWNED
  std::cout<<'\t'<<table.builds<<'\t'<<table.computedRows<<'\t'<<(table.table.capacity()+table.keys.capacity())*sizeof(double);
 #endif
  std::cout<<'\n'<<std::flush;
 }
#ifdef HN_OWNED
  for(double source:{44056.,47952.,11024.,44056.25}){
   Reader rd(source);juce::AudioBuffer<float> all,left,right,scratch;hypha::high_quality_src::PhaseTable table;
   bool ok=readReferenceVisualAudio(rd,44000,512,44100,2,all,scratch,{},&table)
      &&readReferenceVisualAudio(rd,44000,173,44100,2,left,scratch,{},&table)
      &&readReferenceVisualAudio(rd,44173,339,44100,2,right,scratch,{},&table);
   for(int c=0;c<2;++c) ok &= !std::memcmp(all.getReadPointer(c),left.getReadPointer(c),173*4)
      &&!std::memcmp(all.getReadPointer(c)+173,right.getReadPointer(c),339*4);
   std::cout<<"unusual-page-bits/"<<source<<'\t'<<table.builds<<'\t'<<(ok&&table.builds==1?"PASS":"FAIL")<<'\n';
   if(!ok||table.builds!=1)return 1;
  }
#endif

}
