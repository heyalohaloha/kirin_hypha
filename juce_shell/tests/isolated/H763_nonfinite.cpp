#include "../../src/live_compare/LiveCompareSession.h"
#include "../../src/HyphaPostReturnFade.h"
#include "../../src/local_blind/LocalBlindTransition.h"
#include "../../src/reference_audition/ReferenceHeldAttenuation.h"
#include <iostream>
#include <cmath>
#include <vector>
#include <array>
using namespace hypha::live_compare;
using hypha::reference_audition::HeldAttenuation;
using hypha::local_blind::LocalBlindTransition;
struct FadeAudio{
 std::vector<float> values; explicit FadeAudio(int n):values(n,.25f){}
 int getNumSamples()const{return (int)values.size();}
 int getNumChannels()const{return 1;}
 float getSample(int,int i)const{return values[i];}
 float* getWritePointer(int){return values.data();}
 void clear(){std::fill(values.begin(),values.end(),0.f);}
};
int fails=0;
void result(const char* path,int rate,int block,const char* bad,bool ok,int badCount,int progressed){
 std::cout<<path<<'\t'<<rate<<'\t'<<block<<'\t'<<bad<<'\t'<<badCount<<'\t'<<progressed<<'\t'<<(ok?"PASS":"FAIL")<<'\n';if(!ok)++fails;
}
int main(){
 std::cout<<"path\trate\tblock\tbad\tzeroed_count\tprogress_samples\tresult\n";
 for(int rate:{44100,48000,96000})for(int block:{32,512,4096})for(auto [name,bad]:std::array<std::pair<const char*,float>,2>{{{"NaN",NAN},{"Inf",INFINITY}}}){
  std::vector<float> a(block,.25f),b(block,.25f);float* ap[]={a.data()}, *bp[]={b.data()};a[0]=bad;
  PostLevel x,y;x.configure(rate);y.configure(rate);x.jump(.5f);y.jump(.5f);
  x.apply(ap,1,block,1.f);y.apply(bp,1,block,1.f);
  bool ok=a[0]==0.f&&x.value()==y.value();for(int i=1;i<block;i++)ok&=a[i]==b[i];
  result("PostLevel_active",rate,block,name,ok,a[0]==0.f,block);
  PostLevel u; u.configure(rate); std::fill(a.begin(),a.end(),.25f);a[0]=bad;u.apply(ap,1,block,1.f);
  ok=a[0]==0.f&&u.value()==1.f;for(int i=1;i<block;i++)ok&=a[i]==.25f;
  result("PostLevel_unity",rate,block,name,ok,a[0]==0.f,block);
  HeldAttenuation h,k;h.prepare(rate);k.prepare(rate);h.hold(-6.020599913);k.hold(-6.020599913);
  juce::AudioBuffer<float> ar(1,block),br(1,block);
  for(int i=0;i<block;i++){ar.getWritePointer(0)[i]=br.getWritePointer(0)[i]=.25f;}
  ar.getWritePointer(0)[0]=bad;h.apply(ar,true,true);k.apply(br,true,true);
  ok=ar.getSample(0,0)==0.f;for(int i=1;i<block;i++)ok&=ar.getSample(0,i)==br.getSample(0,i);
  result("HeldAttenuation_active",rate,block,name,ok,ar.getSample(0,0)==0.f,block);
  LocalBlindTransition l,m;int fade=int(rate*.005+.5);l.nextSourceWeight(false,fade);m.nextSourceWeight(false,fade);
  int zeros=0;ok=true;
  for(int i=0;i<block;i++){float w=l.nextSourceWeight(true,fade),v=m.nextSourceWeight(true,fade);
   float sample=LocalBlindTransition::blend(i==0?bad:.25f,-.25f,w);
   float reference=LocalBlindTransition::blend(.25f,-.25f,v);
   if(i==0) {zeros+=sample==0;ok&=sample==0;}else ok&=sample==reference;ok&=w==v;}
  result("LocalBlindTransition",rate,block,name,ok,zeros,block);
  {
   hypha::signal_measure::PostReturnFade f,g;f.muted();g.muted();
   FadeAudio a(block),b(block);a.values[1]=bad;
   f.pass(a,rate);g.pass(b,rate);bool pass=a.values[1]==0.f&&f.active()==g.active();
   for(int i=0;i<block;i++)if(i!=1)pass&=a.values[i]==b.values[i];
   result("PostReturnFade_active",rate,block,name,pass,a.values[1]==0.f,block);
  }
  CandidateTransition c,e;std::fill(a.begin(),a.end(),.25f);std::fill(b.begin(),b.end(),.25f);
  c.apply(ap,1,block,fade,true,false,true);e.apply(bp,1,block,fade,true,false,true);
  std::fill(a.begin(),a.end(),-.25f);std::fill(b.begin(),b.end(),-.25f);a[0]=bad;
  c.apply(ap,1,block,fade,false,true,false);e.apply(bp,1,block,fade,false,true,false);
  ok=a[0]==0.f&&c.pending()==e.pending();for(int i=1;i<block;i++)ok&=a[i]==b[i];
  result("CandidateTransition_active",rate,block,name,ok,a[0]==0.f,block);
 }
 std::cerr<<"failures="<<fails<<'\n';return fails?1:0;
}
