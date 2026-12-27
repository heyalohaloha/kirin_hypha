#define main source_truth_main
#include "reference_src_truth.cpp"
#undef main
#include "ReferenceProbeAudio.cpp"
#include <cstring>
int main(){
 int pass=0,fail=0;
 for(int sr:{44100,48000,88200,96000,176400,192000})for(int hr:{44100,48000,88200,96000,176400,192000})for(int ch:{1,2}){
  ToneReader rd(sr,ch,19000);juce::AudioBuffer<float> out,scratch;std::vector<float> probe;
  bool ok=readReferenceVisualAudio(rd,hr,129,hr,ch,out,scratch)
     && readReferenceProbe(rd,sr,129,hr,ch,probe,ReferenceProbeSourceBounds{sr,sr*2});
  double err=0;for(int i=0;i<129&&ok;++i)for(int c=0;c<ch;++c)
    err=std::max(err,std::abs(double(out.getSample(c,i))-probe[i*ch+c]));
  ok &= err==0;(ok?pass:fail)++;
  std::cout<<sr<<'/'<<hr<<'/'<<ch<<'\t'<<0<<'\t'<<err<<'\t'<<(ok?"PASS":"FAIL")<<'\n';
 }
 std::cerr<<"pass="<<pass<<" fail="<<fail<<'\n';return fail?1:0;
}
