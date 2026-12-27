#include "live_compare/CandidateTransition.h"
#include <iostream>
#include <cmath>
using namespace hypha::live_compare;
int main(){
 CandidateTransition t;
 float x[2]={0.4f,0.4f},y[2]={0.8f,0.8f};float* b[]={x,y};
 bool stable=!t.apply(b,2,2,8,true,false);
 x[0]=x[1]=-0.2f;y[0]=y[1]=-0.1f;
 t.apply(b,2,2,8,false,true);
 float before=x[1];
 x[0]=x[1]=-0.2f;y[0]=y[1]=-0.1f;
 t.apply(b,2,2,4,false,false);
 bool smooth=std::abs(x[0]-(before-0.075f))<1e-6f;
 x[0]=x[1]=-0.2f;
 t.apply(b,1,2,4,false,false);
 bool changed=x[0]==-0.2f&&x[1]==-0.2f;
 std::cout<<stable<<smooth<<changed<<"\n";
 return stable&&smooth&&changed?0:1;
}
