#include "live_compare/RecordLoopWrapWitness.h"
#include "local_blind/ExactRangeCapture.h"
#include <iostream>
#include <cmath>
#include <limits>
#include <cstdlib>
namespace lc=hypha::live_compare;
namespace lb=hypha::local_blind;
int main(int argc,char**argv){
 if(argc!=2)return 2;
 int rows=0,fail=0;
 std::cout<<"metric\tfixture\trate\tblock\texpected\tproduct\ttolerance\tstatus\tscope\n";
 auto row=[&](const char* metric,const char* name,int rate,int block,double expected,double actual,const char* scope){
  bool ok=std::isfinite(actual)&&std::abs(actual-expected)<1e-6;++rows;fail+=!ok;
  std::cout<<metric<<'\t'<<name<<'\t'<<rate<<'\t'<<block<<'\t'<<expected<<'\t'<<actual<<"\texact\t"<<(ok?"PASS":"OUT")<<'\t'<<scope<<'\n';
 };
 for(int rate:{44100,48000,88200,96000,176400,192000})for(int block:{32,480,512,2048}){
   const std::int64_t lap=2*static_cast<std::int64_t>(rate);
   // Exact host loop at 120 BPM for four beats. Start near boundary to avoid
   // thousands of unrelated blocks per fixture.
   for(int k=0;k<4;++k){
    auto position=lap-block-static_cast<std::int64_t>(k*(block/4));
    lc::RecordLoopWrapWitness witness;
    int got=0,want=0;
    for(int step=0;step<12;++step){
     lc::LoopContext loop{true,true,2.0*position/rate,0.,4.,120.};
     bool wrap=witness.observe(loop,true,true,position,block,rate,0);
     if(step>0&&position<block)++want;
     got+=wrap;
     position=(position+block)%lap;
    }
    row("Record label","normal loop",rate,block,want,got,"actual RecordLoopWrapWitness; label not PCM proof");
   }
   lc::RecordLoopWrapWitness seek;
   lc::LoopContext origin{true,true,1.,0.,4.,120.},target{true,true,0.,0.,4.,120.};
   seek.observe(origin,true,true,rate/2,block,rate,0);
   row("Record label","seek",rate,block,0,seek.observe(target,true,true,0,block,rate,0),"actual no false loop on seek");
   lc::RecordLoopWrapWitness stop;
   stop.observe(origin,true,true,rate/2,block,rate,0);
   stop.observe(origin,false,true,rate/2+block,block,rate,0);
   row("Record label","stop restart",rate,block,0,stop.observe(target,true,true,0,block,rate,0),"actual stop boundary");
   // Actual half-open capture building block (local blind not Record). Place
   // high single sample just before/at/last/after endpoint. PCM must be exact.
   for(int edge:{-1,0,1,2}){
    const int duration=rate/5+3,start=block+1;
    const int mark=edge==-1?start-1:edge==0?start:edge==1?start+duration-1:start+duration;
    lb::ExactRangeCapture capture({1,(std::uint32_t)rate,2,start,duration},std::size_t(duration)*2*sizeof(float));
    std::vector<float> l(block),r(block);
    for(int i=0;i<start+duration+block;i+=block){
     for(int j=0;j<block;++j){l[j]=r[j]=i+j==mark?.9f:0.01f;}
     const float* p[]={l.data(),r.data()};capture.push(p,2,block,i,1,true,rate);
    }
    const auto* pcm=capture.completedPcm();
    row("range samples","local exact range",rate,block,duration*2,pcm?pcm->size():0,"actual half-open capture primitive; not Record endpoint");
    float peak=0.;if(pcm)for(auto x:*pcm)peak=std::max(peak,std::abs(x));
    row("range peak","local exact range",rate,block,edge==0||edge==1?.9:.01,peak,"actual copied PCM single-sample mark");
   }
   lb::ExactRangeCapture gap({1,(std::uint32_t)rate,2,0,block*3},std::size_t(block*3)*2*sizeof(float));
   std::vector<float> x(block,.1f);const float* p[]={x.data(),x.data()};
   gap.push(p,2,block,0,1,true,rate);gap.push(p,2,block,block+1,1,true,rate);
   row("range gap","local exact range",rate,block,1,gap.state()==lb::CaptureState::invalid&&!gap.completedPcm(),"actual partial not presented");
 }
 // A sample-rate transition cannot make the previous format's PPQ
 // observation into a new host loop witness.
 for(int block:{32,480,512,2048}) {
  lc::RecordLoopWrapWitness w;
  const auto newRate=96000;
  const std::int64_t before=192000-block;
  lc::LoopContext end{true,true,2.*before/newRate,0.,4.,120.};
  lc::LoopContext begin{true,true,0.,0.,4.,120.};
  w.observe(end,true,true,before,block,48000,0);
  row("Record rate boundary","48 to 96",newRate,block,0,w.observe(begin,true,true,0,block,newRate,0),"actual Record label; old rate not eligible");
 }
 if(std::string(argv[1])=="overflow"){
   lc::RecordLoopWrapWitness w;lc::LoopContext l{true,true,0.,0.,4.,120.};
   w.observe(l,true,true,std::numeric_limits<std::int64_t>::max(),1,48000,0);
   row("Record range","overflow",48000,1,0,w.observe(l,true,true,0,1,48000,0),"invalid unrepresentable callback endpoint must be rejected");
 }
 std::cerr<<rows<<" rows "<<fail<<" outside\n";return fail?1:0;
}
