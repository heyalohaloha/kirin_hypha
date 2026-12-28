#include "reference_audition/ReferenceBlauertBands.h"
#include <iostream>
#include <iomanip>
#include <cstdlib>
using namespace hypha::reference_audition;
int main(){int fail=0;std::cout<<"metric\tfixture\trate\tblock\texpected\tproduct\ttolerance\tstatus\tscope\n";
auto row=[&](const char* name,double want,double got){bool ok=std::isnan(want)?std::isnan(got):std::isfinite(got)&&std::abs(got-want)<.0001;fail+=!ok;std::cout<<"Blauert\t"<<name<<"\t-\t-\t"<<std::setprecision(12)<<want<<'\t'<<got<<"\t0.0001\t"<<(ok?"PASS":"OUT")<<"\tactual Reference band contrast; not perceived direction\n";};
std::vector<double> f{300,350,400,891,1000,1122,3000,3500,4000};
for(float base:{-80,-60,-40,-20})for(float x:{-12,-6,0,6,12})for(float y:{-6,0,6})for(float z:{-6,0,6}){std::vector<float> db{base+x,base+x,base+x,base+y,base+y,base+y,base+z,base+z,base+z};row("contrast independent means",y-(x+z)/2.,blauertContrastDb(f,db));}
std::vector<float> db{-30,-30,-30,-20,-20,-20,-40,-40,-40};
for(size_t j=0;j<f.size();++j){auto invalid=f;invalid[j]=NAN;row("nonfinite center",NAN,blauertContrastDb(invalid,db));}
auto dup=f;dup[1]=dup[0];row("duplicate center",NAN,blauertContrastDb(dup,db));auto rev=f;std::swap(rev[4],rev[5]);row("reversed centers",NAN,blauertContrastDb(rev,db));
return fail?1:0;}
