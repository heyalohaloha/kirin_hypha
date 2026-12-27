#include "HyphaSpectrumPresentation.h"
#include "HyphaSpectrumPeakFall.h"
#include <iostream>
#include <iomanip>
#include <cstdlib>
using namespace hypha::spectrum_presentation;
int failures=0;
void row(const char* metric,const char* fixture,double want,double got,double tol){
 bool pass=std::isfinite(got)&&std::abs(got-want)<=tol; failures+=!pass;
 std::cout<<metric<<'\t'<<fixture<<"\t-\t-\t"<<std::setprecision(12)<<want<<'\t'<<got<<'\t'<<tol<<'\t'<<(pass?"PASS":"OUT")<<"\tactual standalone display component\n";
}
int main(){
 std::cout<<"metric\tfixture\trate\tblock\texpected\tproduct\ttolerance\tstatus\tscope\n";
 for(double tau:{150.,200.,1000.,3000.,10000.})for(double frac:{.01,.1,.25,.5,1.,2.,3.,5.})for(float target:{-72.f,-12.f,12.f,72.f})for(int n:{1,2,7,30}){
  std::array<float,1> d{0},t{target};
  for(int i=0;i<n;++i)advanceAverageCurve(d,t,tau*frac/n,tau);
  row("average response","exp(-t/tau)",target*(1-std::exp(-frac)),d[0],.0002);
 }
 for(double t:{0.,100.,1499.,1500.,1501.,2000.,5000.,10000.,100000.})for(float loud:{-10.f,-20.f,-30.f,-40.f}){
  PeakFall<1> p; std::array<float,1> a{loud},b{-90.f}; p.accept(a,a,1000);p.accept(b,b,1000);
  p.advance(b,1000+t);row("peak hold","normal",std::max(-90.,loud-4*std::max(0.,t-1500)/1000),p.values()[0],.0001);
 }
 for(double bad:{NAN,INFINITY,-INFINITY}){
  std::array<float,1> a{-10},b{-90};
  PeakFall<1> p;p.accept(a,a,1000);p.accept(b,b,1033);
  p.advance(b,bad);p.advance(b,3000);row("peak clock","invalid advance then recovery",-12,p.values()[0],.0001);
  PeakFall<1> q;q.accept(a,a,1000);q.accept(b,b,1033);q.pause(b,bad);q.advance(b,3000);row("peak clock","invalid pause ignored",-12,q.values()[0],.0001);
  PeakFall<1> r;r.accept(a,a,1000);r.accept(b,b,1033);r.pause(b,1500);r.resume(bad);r.resume(2000);r.advance(b,3000);row("peak clock","invalid resume ignored",-10,r.values()[0],.0001);
 }
 return failures?1:0;
}
