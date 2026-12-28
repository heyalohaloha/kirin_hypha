#include "HyphaVuRectifier.h"
#include <iostream>
#include <array>
#include <chrono>
#include <vector>
#include <algorithm>
using namespace hypha::hybrid_vu;
int main(){
 int fail=0,oldfail=0,total=0;constexpr double pi=3.14159265358979323846;
 for(int rate:{44100,48000,88200,96000,176400,192000}){
  std::vector<double> freq;for(int q=3;q<=12;q++)for(int p=1;2*p<q;p++)freq.push_back(double(rate)*p/q);
  for(int i=-12;i<=17;i++)freq.push_back(1000.*std::pow(2.,i/3.));
  for(double f:freq){if(f>=rate*.5||f<25)continue;
   for(int phase=0;phase<16;phase++){
    Rectifier r;r.prepare(rate);double linear=0,old=0;const int n=rate/5,warm=64;
    for(int i=0;i<n+warm;i++){float x=float(.5*std::sin(2*pi*(f*i/rate+phase/16.)));auto y=r.push(x);if(i>=warm){linear+=y;old+=std::abs(x);}}
    double truth=.5,actual=linear/n*pi/2,legacy=old/n*pi/2,err=20*std::log10(actual/truth),eold=20*std::log10(legacy/truth);
    double tol=f>=35&&f<=10000?.2:.5;bool gate=f<=16000;bool bad=gate&&std::abs(err)>tol; fail+=bad;oldfail+=gate&&std::abs(eold)>tol;total++;
    std::cout<<rate<<'\t'<<f<<'\t'<<phase<<'\t'<<eold<<'\t'<<err<<'\t'<<tol<<'\t'<<gate<<'\t'<<!bad<<'\n';
   }
  }
 }
 std::cerr<<"rows="<<total<<" old="<<oldfail<<" new="<<fail<<"\n";
 // 64 frames × two channels; actual FIR path vs rectifier-only baseline.
 std::array<float,128> x{};for(int i=0;i<128;i++)x[i]=float(.5*std::sin(i*.37));
 std::array<Rectifier,2> r;for(auto& a:r)a.prepare(48000);
 volatile double sink=0;for(bool newPath:{false,true}){
  auto t=std::chrono::steady_clock::now();
  for(int b=0;b<30000;b++){double tmp=0;for(int i=0;i<128;i++)tmp+=newPath?r[i%2].push(x[i]):std::abs(x[i]);sink=sink+tmp;}
  double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count()/30000;
  std::cerr<<(newPath?"new":"old")<<" us="<<us<<"\n";
 }
 return fail!=0;
}
