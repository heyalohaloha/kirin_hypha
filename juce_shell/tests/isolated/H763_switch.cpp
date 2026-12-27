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
int thresholdFailures=0;
struct Metric{
 double maxStep=0, maxZero=0, zero=0, endpoint=0;
 float last; int count=0, begin, end;
 explicit Metric(float a,int r):last(a),begin(0),end(int(r*.02)){ }
 void consume(float v){if(count<end)maxStep=std::max(maxStep,std::abs(double(v)-last)); if(std::abs(v)<1e-9)zero++;else{maxZero=std::max(maxZero,zero);zero=0;}last=v;++count;}
 void report(const char* name,const char* proof,int rate,int block,double expected){maxZero=std::max(maxZero,zero);endpoint=std::abs(double(last)-expected);
 const std::string scene(name);
 const bool immediate=scene=="pause"||scene=="seek";
 const bool returned=scene=="AUTO_SIGNAL_return";
 const bool display=scene=="MONO_SIDE_display";
 const auto normalized=display?0.:maxStep/(returned?.25:.5);
 const auto limit=returned?1.05*3.14159265358979323846/(2*.020*rate):1.05/(.005*rate);
 const double endpointDb=std::abs(last)>0&&std::abs(expected)>0?std::abs(20*std::log10(std::abs(last/expected))):999.;
 const bool pass=(immediate||normalized<=limit)&&endpointDb<=.01;
 if(!pass)++thresholdFailures;
 std::cout<<name<<'\t'<<proof<<'\t'<<rate<<'\t'<<block<<'\t'<<maxStep<<'\t'<<db(maxStep)<<'\t'<<endpoint<<'\t'<<db(endpoint)<<'\t'<<maxZero<<'\t'<<maxZero*1000/rate<<'\t'<<normalized<<'\t'<<limit<<'\t'<<endpointDb<<'\t'<<(pass?(immediate?"PASS_IMMEDIATE_SAFETY":"PASS"):"FAIL")<<'\n';}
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
 std::cout<<std::setprecision(12)<<"scene\tstatus\trate\tblock\tstep_abs\tstep_dbfs\tend_abs_error\tend_error_dbfs\tzero_run_samples\tzero_ms\tgain_step_abs\tgain_limit\tendpoint_gain_db_error\tcriterion\n";
 for(int rate:{44100,48000,96000})for(int block:{32,512,4096}){
  const int fade=std::max(1,int(rate*.005+.5));int blocks=(int(rate*.7)+block-1)/block;
  // Actual LocalBlindTransition, current pre and post constant, zero outside sample stream is not inserted.
  LocalBlindTransition lb;lb.nextSourceWeight(false,fade);Metric blind(A,rate);
  for(int k=0;k<blocks;k++)for(int i=0;i<block;i++)blind.consume(LocalBlindTransition::blend(A,B,lb.nextSourceWeight(true,fade)));
  blind.report("BLIND","actual-pure-LocalBlindTransition",rate,block,B);
  // Actual post-fade arithmetic only. Muting authority is not exercised; one final muted block is excluded.
  PostReturnFade p;p.muted();Metric sig(0,rate);Audio a; a.samples.resize(block);
  for(int k=0;k<blocks;k++){std::fill(a.samples.begin(),a.samples.end(),A);p.pass(a,rate);for(auto v:a.samples)sig.consume(float(v));}
  sig.report("AUTO_SIGNAL_return","actual-pure-PostReturnFade",rate,block,A);
  // PostRenderer actual adjacent synthetic PRE/POST pair, not DAW.
  Pair q(rate,block);bool ready=q.settle(false);if(!ready)return 2;Metric swap(A,rate);
  for(int k=0;k<blocks;k++){q.step(true);for(float v:q.post[0])swap.consume(v);}
  swap.report("PRE_POST_switch",ready?"actual-pure-PostRenderer":"unsettled_fixture",rate,block,B);
  Pair stop(rate,block);ready=stop.settle(true);if(!ready)return 3;Metric pause(B,rate);
  for(int k=0;k<blocks;k++){stop.step(false,false,k==0);for(float v:stop.post[0])pause.consume(v);}
  pause.report("pause","actual-pure-PostRenderer",rate,block,A);
  Pair seek(rate,block);ready=seek.settle(true);if(!ready)return 4;Metric moved(B,rate);seek.projectShift+=rate;
  for(int k=0;k<blocks;k++){seek.step(false,true,k==0);for(float v:seek.post[0])moved.consume(v);}
  moved.report("seek","actual-pure-PostRenderer",rate,block,A);
  // Same actual class lower/return. Full ref render has JUCE, so these four analogues are NOT native products.
  Metric ref(A,rate),ab(B,rate),song(B,rate),ms(A,rate);float w=0,wr=1,sw=0;const float step=float(1.0/(rate*.005));
  for(int k=0;k<blocks;k++)for(int i=0;i<block;i++){
    w=std::min(1.f,w+step);wr=std::max(0.f,wr-step);sw=std::min(1.f,sw+step);
    ref.consume(w==1.f?B:A+(B-A)*w);ab.consume(wr==0.f?A:A+(B-A)*wr);
    song.consume(B+(A-B)*sw);ms.consume(A);
  }
  ref.report("REFERENCE_switch","source-model-ReferenceRuntimeV2Realtime",rate,block,B);
  ab.report("A_B_return","source-model-ReferenceRuntimeV2Realtime",rate,block,A);
  song.report("song_switch","source-model-ReferenceRuntimeV2Realtime",rate,block,A);
  ms.report("MONO_SIDE_display","no-output-change-source-model",rate,block,A);
 }
 return thresholdFailures?1:0;
}
