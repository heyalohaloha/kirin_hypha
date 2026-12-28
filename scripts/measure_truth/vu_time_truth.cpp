#include "HyphaVuNeedleMotion.h"
#include "HyphaVuLiveTap.h"
#include <iostream>
#include <iomanip>
#include <vector>
#include <cmath>
using namespace hypha::hybrid_vu;
int failures=0;
void row(const char* metric,const char* fixture,int rate,int block,double want,double got,double tol){bool ok=std::isfinite(got)&&std::abs(got-want)<=tol;failures+=!ok;std::cout<<metric<<'\t'<<fixture<<'\t'<<rate<<'\t'<<block<<'\t'<<std::setprecision(12)<<want<<'\t'<<got<<'\t'<<tol<<'\t'<<(ok?"PASS":"OUT")<<"\tactual standalone VU\n";}
// Independent continuous transfer from target overswing and 99% time, solve first crossing by bisection.
struct Truth{double z,w;Truth(){double l=std::log(.0125);z=-l/std::sqrt(M_PI*M_PI+l*l);double low=0,high=30;for(int i=0;i<100;++i){w=(low+high)/2;if(step(.3)<.99)low=w;else high=w;}w=(low+high)/2;}double step(double t)const{if(t<=0)return 0;double wd=w*std::sqrt(1-z*z);return 1-std::exp(-z*w*t)*(std::cos(wd*t)+z*w/wd*std::sin(wd*t));}};
int main(){std::cout<<"metric\tfixture\trate\tblock\texpected\tproduct\ttolerance\tstatus\tscope\n";Truth truth;
 for(int rate:{44100,48000,88200,96000,176400,192000})for(int block:{32,64,480,512,1024,2048})for(int calibration:{-10,-12,-14,-16,-18,-20}){
  LiveTap tap;tap.prepare(rate,2048);tap.setEnabled(true);const double amp=std::pow(10.,calibration/20.);const int n=rate*3/10;std::vector<float> pcm(block);int pos=0;
  while(pos<n){int take=std::min(block,n-pos);for(int i=0;i<take;++i)pcm[i]=float(amp*std::sin(2*M_PI*1000*(pos+i)/rate));tap.push(pcm.data(),take,1);pos+=take;}
  const auto reading=tap.reading();row("VU burst 300ms","1kHz",rate,block,truth.step(.3),reading.needles[0].value/amp,.006);
  // 0.1 s after end: move the same physical state on GUI at 30/60/120 Hz.
  for(int hz:{30,60,120}){NeedleMotion ui;ui.restore(reading.needles[0]);for(int j=0;j<hz/10;++j)ui.advance(1./hz);double want=truth.step(.4)-truth.step(.1);row("VU return","300ms burst then 100ms",rate,hz,want,ui.position()/amp,.008);}
 }
 for(double bad:{double(NAN),double(INFINITY),double(-INFINITY)}){
  for(int which=0;which<3;++which){NeedleMotionPair pair; pair.setVisible(true);LiveReading a;a.coherent=true;a.channels=2;a.generation=1;a.needles[0].value=.25;a.needles[1].value=.5;pair.accept(a);pair.tick(0);
    auto b=a;b.generation=2;if(which==0)b.needles[0].value=bad;if(which==1)b.needles[1].velocity=bad;if(which==2){b.checkpointCount=1;b.aheadSeconds=.1;b.checkpoints[0].aheadSeconds=0;b.checkpoints[0].needles[0].value=bad;}
    pair.accept(b);row("invalid receipt","left preserved",0,which,.25,pair.position(0),0);row("invalid receipt","right preserved",0,which,.5,pair.position(1),0);
  }
 }
 return failures?1:0;
}
