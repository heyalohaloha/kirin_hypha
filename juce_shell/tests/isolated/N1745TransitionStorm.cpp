#include "live_compare/CandidateTransition.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <random>
using namespace hypha::live_compare;
int main(){
 std::mt19937 gen(1745);
 CandidateTransition t;
 int passed=0,plain=0,mixed=0;
 bool previouslySubstituted=false;
 for(int i=0;i<10000;i++){
  if(i%43==0){t.reset();previouslySubstituted=false;}
  int channels=1+gen()%2, n=1+gen()%32, fade=1+gen()%240;
  bool selected=gen()%2, changed=gen()%3==0;
  bool expectedBit=!t.pending()&&!previouslySubstituted&&!selected;
  std::array<float,64> l{},r{};
  for(int k=0;k<n;k++){l[k]=float(int(gen()%101)-50)/100.f;r[k]=float(int(gen()%101)-50)/100.f;}
  auto a=l,b=r;
  float* p[]={l.data(),r.data()};
  bool transitioning=t.apply(p,channels,n,fade,selected,changed,selected);
  bool ok=true;
  for(int ch=0;ch<channels;ch++)for(int k=0;k<n;k++)ok &= std::isfinite(p[ch][k])&&std::abs(p[ch][k])<=0.500001f;
  if(expectedBit){plain++;ok &= std::memcmp(l.data(),a.data(),n*sizeof(float))==0 && (channels==1||std::memcmp(r.data(),b.data(),n*sizeof(float))==0);}
  if(transitioning)mixed++;
  passed+=ok;
  previouslySubstituted=selected;
 }
 std::cout<<passed<<"/10000 plain="<<plain<<" mixed="<<mixed<<"\n";
 return passed==10000?0:1;
}
