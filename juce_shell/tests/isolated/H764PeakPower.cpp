#include "../../src/app_compare/AppCompareMatch.h"
#include <iostream>
#include <iomanip>
#include <cmath>
#include <algorithm>
using namespace hypha::app_compare;
int main(){
 std::cout<<std::setprecision(10)<<"rate\tblock\tloss_db\tlimited_bins\texpected_db\tactual_db\terror_db\tresult\n";
 int fails=0;
 for(int rate:{44100,48000,96000})for(int block:{32,512,4096})for(double dB:{.1,.49,.51,1.,3.,6.})for(int bins:{1,10,29,30,50,65,66,100,150,200,300}){
  AppPeakLoss<4096> peak;peak.configure(rate);int tick=rate/100, total=300*tick, restricted=bins*tick;double gain=std::pow(10.,-dB/20.);
  for(int begin=0;begin<total;begin+=block){int count=std::min(block,total-begin);for(int i=0;i<count;i++)peak.frame(1.,begin+i>=total-restricted?gain:1.,1.,1.,1.,false);peak.endBlock(1.);}
  double ratio=1-(1-gain*gain)*bins/300.;double want=(gain*gain<.8912509381337456&&bins>=30&&ratio<.8912509381337456)?-10*std::log10(ratio):0;
  double actual=-10*std::log10(peak.powerRatio());double diff=std::abs(actual-want);bool ok=diff<1e-5;fails+=!ok;
  std::cout<<rate<<'\t'<<block<<'\t'<<dB<<'\t'<<bins<<'\t'<<want<<'\t'<<actual<<'\t'<<diff<<'\t'<<(ok?"PASS":"FAIL")<<'\n';
 }
 std::cerr<<"fails="<<fails<<'\n';return fails?1:0;
}
