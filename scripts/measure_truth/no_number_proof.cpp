#include "ProductAutoExportProof.h"
#include <iostream>
#include <array>
#include <string_view>
#include <limits>
using namespace hypha::signal_product::export_proof;
int main(){
 std::array<std::string_view,9> reasons{"","VARYING","BELOW FLOOR","OUT OF RANGE","CLIPPED","NO QUALIFIED RESPONSE","STOPPED","PENDING","CHANGED"};
 int total=0,fail=0,oldfail=0;
 for(int recipe=0;recipe<218;++recipe)
 for(int r=0;r<9;++r)
 for(unsigned raw=0;raw<64;++raw){
  std::array<double,5> v{100.,9.,2.,-5.,3.};
  unsigned expected=0;
  if(r==0&&(raw&32)&&(raw&7))expected=raw;
  if(r==1){if(raw&1)expected|=1;if((raw&24)==24)expected|=24;}
  auto actual=mask(raw,v,100.,reasons[r]);++total;
  fail+=actual!=expected;oldfail+=raw!=expected;
 }
 auto n=std::numeric_limits<double>::quiet_NaN();
 fail+=mask(63,{100.,n,2.,-5.,3.},100.,"")!=61;
 fail+=mask(63,{99.,9.,2.,3.,-5.},100.,"VARYING")!=0;
 fail+=mask(63,{100.,9.,2.,-5.,3.},n,"")!=0;
 std::cout<<"cases="<<total<<" old_fail="<<oldfail<<" new_fail="<<fail<<"\n";return !!fail;
}
