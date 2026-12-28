#include "ProductDenseSweepModel.h"
#include <iostream>
using namespace hypha::signal_product;
int main(){
 NativeDenseSweep d{};DenseSweepModel m{};
 if(sizeof(d)!=19352||offsetof(NativeDenseSweep,rows)!=72||d.rows.size()!=241)return 1;
 for(const auto& row:d.rows)if(row.flags||row.count)return 1;
 d.version=1;d.bytes=sizeof(d);d.count=241;d.rate=44100;d.run=1;d.session=2;d.generation=3;d.sweepPlan=4;d.sweepReceipt=5;d.pinkPlan=6;d.pinkReceipt=7;
 for(int i=0;i<241;++i){auto& p=d.rows[i];p.nominalHz=i==0?20.:i==240?20000.:20.*std::pow(1000.,i/240.);}
 d.rows[1].flags=1;d.rows[1].observedHz=d.rows[1].nominalHz;d.rows[1].count=3;d.rows[1].coherence=0.99;
 d.rows[2]=d.rows[1];d.rows[2].nominalHz=d.rows[2].observedHz=20.*std::pow(1000.,2/240.);d.rows[2].flags=2;
 if(!decodeDenseSweep(d,m)||!m.rows[1].numericAvailable()||m.rows[2].numericAvailable()||!m.rows[2].lineAvailable()
    ||m.rows[240].state!=DenseSweepState::outsideRange||m.rows[0].lineAvailable())return 2;
 d.rows[1].coherence=.89;if(decodeDenseSweep(d,m))return 3;d.rows[1].coherence=.99;
 d.pinkReceipt=d.sweepReceipt;if(decodeDenseSweep(d,m))return 4;
 std::cout<<"ABI\t"<<sizeof(d)<<"\t"<<d.rows.size()<<"\tPASS; flag1/2/gap/outside and foreign receipt guard\n";return 0;
}
