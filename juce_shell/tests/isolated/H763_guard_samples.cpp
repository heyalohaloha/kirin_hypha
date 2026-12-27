#include "../../src/live_compare/LiveCompareSession.h"
#include "../../src/local_blind/LocalBlindTransition.h"
#include "../../src/HyphaPostReturnFade.h"
#include <vector>
#include <iostream>
#include <iomanip>
#include <string>
#include <algorithm>
#include <cmath>
using namespace hypha::live_compare;
using hypha::local_blind::LocalBlindTransition;
using hypha::signal_measure::PostReturnFade;
struct Audio{
 std::vector<double> samples;
 int getNumSamples() const{return (int)samples.size();}
 int getNumChannels() const{return 1;}
 double getSample(int,int i)const{return samples[i];}
 double* getWritePointer(int){return samples.data();}
 void clear(){std::fill(samples.begin(),samples.end(),0);}
};
constexpr float A=.25f, B=-.25f;
float db(double x){return x>0?float(20*std::log10(x)):-999.f;}
struct Metric{
 double maxStep=0, maxZero=0, zero=0, endpoint=0;
 float last; int count=0, begin, end;
 explicit Metric(float a,int r):last(a),begin(0),end(int(r*.02)){ }
 void consume(float v){if(count<end)maxStep=std::max(maxStep,std::abs(double(v)-last)); if(std::abs(v)<1e-9)zero++;else{maxZero=std::max(maxZero,zero);zero=0;}last=v;++count;}
 void report(const char* name,const char* proof,int rate,int block,double expected){maxZero=std::max(maxZero,zero);endpoint=std::abs(double(last)-expected);std::cout<<name<<'\t'<<proof<<'\t'<<rate<<'\t'<<block<<'\t'<<maxStep<<'\t'<<db(maxStep)<<'\t'<<endpoint<<'\t'<<db(endpoint)<<'\t'<<maxZero<<'\t'<<maxZero*1000/rate<<'\n';}
};
struct Pair{
 std::unique_ptr<Ring> ring=std::make_unique<Ring>();
 PreFeeder feeder;PostRenderer renderer;PostLevel level; std::vector<float> pre[2],post[2];
 int rate,block;std::int64_t clock=0,projectShift=0;constexpr static uint64_t key=0xC0FFEE;
 Pair(int r,int n):rate(r),block(n){ring->initialise(key,r);renderer.prepare(n,r);level.configure(r);for(int c=0;c<2;c++){pre[c].resize(n);post[c].resize(n);}}
 RenderReport step(bool selected,bool playing=true,bool gap=false,bool poison=false,bool inf=false){
  ring->header.demand.store(1);BlockClock b;b.clock=clock;b.project=clock+projectShift;b.frames=block;b.clockValid=b.projectValid=true;b.playing=playing;b.afterGap=gap;
  for(int c=0;c<2;c++){std::fill(pre[c].begin(),pre[c].end(),B);std::fill(post[c].begin(),post[c].end(),A);}if(poison)pre[0][0]=inf?INFINITY:NAN;
  const float* in[]={pre[0].data(),pre[1].data()};feeder.feed(*ring,b,in,2);float* out[]={post[0].data(),post[1].data()};
  auto report=renderer.render(*ring,key,rate,b,out,2,selected,1.f,level,1.f,1.f);
  clock+=block; return report;
 }
 bool settle(bool preSelected){for(int i=0;i<256;i++){auto r=step(preSelected);if(r.stableSource && post[0].back()==(preSelected?B:A))return true;}return false;}
};
int main(){
 int fails=0;
 std::cout<<"rate\tblock\tpoison\tfault_recovery\tfirst_finite_A\tbad_output\tfirst_stable_pre_frame\trecovery_ms\tresult\n";
 for(int rate:{44100,48000,96000})for(int block:{32,512,4096})for(bool inf:{false,true}){
  Pair q(rate,block);if(!q.settle(true))return 2;
  auto fault=q.step(true,true,false,true,inf);
  bool finite=true;for(auto x:q.post[0])finite&=std::isfinite(x);
  int bad=0;for(auto x:q.post[0])bad+=!std::isfinite(x);
  bool correct=fault.reason==RecoveryReason::nonFinite&&fault.guardTripped&&q.post[0][0]==A&&finite;
  int frames=0;bool stable=false;
  for(int i=0;i<1024;i++){auto r=q.step(true);frames+=block;for(auto x:q.post[0])bad+=!std::isfinite(x);
   if(r.stableSource&&r.preAudible&&q.post[0].back()==B){stable=true;break;}}
  correct&=stable&&bad==0; if(!correct)++fails;
  std::cout<<rate<<'\t'<<block<<'\t'<<(inf?"Inf":"NaN")<<'\t'<<fault.guardTripped<<'\t'<<A<<'\t'<<bad<<'\t'<<frames<<'\t'<<1000.0*frames/rate<<'\t'<<(correct?"PASS":"FAIL")<<'\n';
 }
 return fails?1:0;
}
