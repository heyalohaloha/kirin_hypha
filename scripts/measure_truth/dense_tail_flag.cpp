#include "ProductDenseSweepModel.h"
#include <iostream>
#include <cmath>
#include <string>
using namespace hypha::signal_product;
int main(){int fails=0;for(int fs:{44100,48000,88200,96000,176400,192000}){NativeDenseSweep x{};x.version=1;x.bytes=sizeof x;x.count=241;x.rate=fs;x.run=1;x.session=2;x.generation=3;x.sweepPlan=4;x.sweepReceipt=5;x.pinkPlan=6;x.pinkReceipt=7;for(size_t i=0;i<x.rows.size();i++){auto&r=x.rows[i];r.nominalHz=i==240?20000.:20.*pow(1000.,double(i)/240.);r.loHz=r.hiHz=r.nominalHz;}x.rows[40].flags=3;for(auto i:{39,41}){auto&r=x.rows[i];r.flags=1;r.count=3;r.observedHz=r.nominalHz;r.coherence=1;r.gainDb=-3;}
DenseSweepModel out{};bool ok=decodeDenseSweep(x,out);bool gap=ok&&!out.rows[40].numericAvailable()&&!out.rows[40].lineAvailable()&&out.rows[39].lineAvailable()&&out.rows[41].lineAvailable();bool reason=ok&&std::string(out.rows[40].reason())=="The sweep ended before this frequency settled.";bool malformed=false;if(ok){x.rows[40].gainDb=42;malformed=!decodeDenseSweep(x,out);}int pass=ok&&gap&&reason&&malformed;fails+=!pass;std::cout<<fs<<'\t'<<ok<<'\t'<<gap<<'\t'<<reason<<'\t'<<malformed<<'\t'<<pass<<'\n';}return fails?1:0;}
