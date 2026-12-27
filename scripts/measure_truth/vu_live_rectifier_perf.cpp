#include "HyphaVuLiveTap.h"
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <cstdlib>
int main(int argc,char**argv){
 int rate=argc>1?atoi(argv[1]):48000,frames=argc>2?atoi(argv[2]):64;
 hypha::hybrid_vu::LiveTap tap;tap.prepare(rate,frames);tap.setEnabled(true);
 std::array<float,1024> x{};for(int i=0;i<frames*2;i++)x[i]=float(.5*std::sin(i*.37));
 for(int i=0;i<2000;i++)tap.push(x.data(),frames,2);
 auto t=std::chrono::steady_clock::now();for(int i=0;i<20000;i++)tap.push(x.data(),frames,2);auto us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count()/20000;
 std::cout<<us<<'\n';auto read=tap.readEndpoint();return !read.coherent;
}
