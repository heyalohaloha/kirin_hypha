#include "../../juce_shell/tools/app_compare_mac/TapFormat.h"
#include <iostream>
#include <string>
using namespace hypha::app_compare::mac;
int main(){int pass=0,fail=0;auto row=[&](std::string name,double expected,double actual,double tol,bool ok){(ok?pass:fail)++;std::cout<<name<<'\t'<<expected<<'\t'<<actual<<'\t'<<tol<<'\t'<<(ok?"PASS":"FAIL")<<'\n';};
 for(int rate:{44100,48000,96000})for(int ch:{1,2})for(int planar:{0,1})for(int buffers:{1,2}){
  // The native HAL callback uses this shape contract and rejects before reading PCM.
  bool actual=supportedBufferLayout({unsigned(rate),unsigned(ch)},planar,buffers);
  bool expected=!planar&&buffers==1;
  row("shape/"+std::to_string(rate)+"/"+std::to_string(ch)+"/"+std::to_string(planar)+"/"+std::to_string(buffers),expected,actual,0,actual==expected);
 }
std::cerr<<"pass="<<pass<<" fail="<<fail<<'\n';return fail?1:0;}
