#include "app_compare/PostAppOutputWitness.h"
#include <iostream>
using namespace hypha::app_compare;
int main(){
 PostAppLocalDawWitness w;
 w.begin(5);
 const auto req=w.request();
 w.publish(req, 6, true, 100, 5);
 bool same=!w.pending(6,true,100,5);
 w.publish(req, 7, true, 101, 5);
 bool prior=w.pending(6,true,101,5);
 bool current=!w.pending(7,true,101,5);
 bool old=w.pending(7,true,100,5);
 std::cout<<same<<prior<<current<<old<<"\n";
 return same&&prior&&current&&old?0:1;
}
