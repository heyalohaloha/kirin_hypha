#include "HelperCaptureQueue.h"
#include <iostream>
using namespace hypha::app_compare::mac;
int main(){
 HelperCaptureQueue<> q; if(!q.prepare())return 2;
 float x[4]={0.1f,-0.2f,0.3f,-0.4f};
 bool ok=true;for(auto f:{Format{0,2},Format{22050,2},Format{192000,2},Format{48000,0},Format{48000,3}}){
  ok&=!q.push(f,x,1,1);
  q.clearQuiescent();
 }
 bool timestamp=!q.push({48000,2},x,1,0);q.clearQuiescent();
 for(auto r:{44100u,48000u,96000u})for(auto channels:{1u,2u}){
  ok&=q.push({r,channels},x,2,2);
  auto b=q.front();ok&=b&&b->format.rate==r&&b->frames==2;
  q.pop();
 }
 std::cout<<"format="<<ok<<" timestamp="<<timestamp<<"\n";
 return ok&&timestamp?0:1;
}
