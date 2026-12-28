#if defined(BASELINE)
#include <cstdint>
#include <climits>
int main(){volatile int frames=480;volatile std::int64_t positionSamples=INT64_MAX-479;
const int64_t blockEnd = positionSamples + (int64_t) frames;
return blockEnd>positionSamples?0:1;}
#else
#include "ProcessorRecordWindow.h"
#include <iostream>
#include <climits>
using namespace hypha;
int main(){
 unsigned count=0,bad=0;
 auto check=[&](RecordWindow v,int a,int b,std::int64_t p,std::uint64_t n){
  ++count;bool pass=v.start==a&&v.end==b&&v.position==p&&v.frames==n;bad+=!pass;
  if(!pass)std::cout<<"FAIL "<<count<<" "<<v.start<<" "<<v.end<<" "<<v.position<<" "<<v.frames<<"\n";
 };
 for(int n:{1,64,441,480,512,2048,4096}){
  check(recordWindow(INT64_MAX-n,n,true,true,false,0,0),0,n,INT64_MAX-n,n);
  check(recordWindow(INT64_MAX-n+1,n,true,true,false,0,0),0,0,INT64_MAX-n+1,0);
  check(recordWindow(INT64_MIN,n,true,true,false,0,0),0,0,0,0);
  check(recordWindow(-n,n,true,true,false,0,0),0,0,0,0);
  check(recordWindow(-n,n,true,true,true,-n,0),0,n,-n,n);
  check(recordWindow(100,n,false,true,false,0,0),0,n,100,n);
 }
 check(recordWindow(100,10,true,true,true,102,108),2,8,102,6);
 check(recordWindow(100,10,true,true,true,200,250),0,0,200,0);
 check(recordWindow(100,0,true,true,true,100,120),0,0,100,0);
 std::cout<<"N1746 record range "<<count-bad<<"/"<<count<<"\n";return bad!=0;
}
#endif
