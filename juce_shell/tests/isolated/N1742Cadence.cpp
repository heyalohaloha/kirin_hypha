#include "signal/ProductStoppedCadenceRegistryV2.h"
#include <iostream>
using namespace hypha::signal_product;
int main(){
 constexpr CadenceWordV2 at=1'000'000'000;
 auto endpoint=[](bool post){
  CadenceDiscoveryV2 x{}; std::strcpy(x.address.project,post?"post":"pre"); std::strcpy(x.address.instance,post?"POST":"PRE");
  std::strcpy(x.selected.project,"pre"); std::strcpy(x.selected.instance,"PRE"); std::strcpy(x.identity,"known-build");
  x.post=post;x.prepare=15;x.epoch=28;x.position=37;x.pid=18;x.rate=48000;x.channels=2;x.precision=32;
  for(unsigned i=0;i<8;++i)x.blocks[i]={81200+i*128,1500000+i*2666667u,at-30000000+i*2666667u,128};
  return x;
 };
 unsigned failures=0;
 for(unsigned i=0;i<8;++i){
  auto pre=endpoint(false),post=endpoint(true); StoppedCadenceRegistryV2 store;
  switch(i){
   case 0: break; case 1:pre.blocks[0].hostNs=0;break;
   case 2:pre.blocks[1].first++;break;case 3:pre.blocks[1].frames=64;break;
   case 4:pre.blocks[0].arrivedNs=at+1;break;case 5:pre.blocks[1].hostNs=pre.blocks[0].hostNs;break;
   case 6:post.blocks[2].first++;break;case 7:post.blocks[1].arrivedNs=0;break;
  }
  const auto token=store.publish(0,pre,at);const bool found=bool(store.find(post,at));
  const bool pass=found==(i==0) && bool(token)==(i==0||i>=6);
  std::cout<<i<<" token="<<bool(token)<<" found="<<found<<" "<<(pass?"PASS":"FAIL")<<"\n";failures+=!pass;
 }
 std::cout<<failures<<" failures\n";return failures?1:0;
}
