#include "measure/AutoMeasuredEta.h"
#include <iostream>
#include <limits>
using namespace hypha::measure_face;
int main(){
 AutoMeasuredEta e;
 e.observe(1,120000,1);if(e.minutes()!=2)return 1;
 e.observe(2,1e100,1);if(e.presentationMinutes()!=0)return 2;
 e.observe(3,std::numeric_limits<double>::infinity(),1);if(e.presentationMinutes()!=0)return 3;
 e.observe(4,4294967295.,1);if(e.presentationMinutes()<=0)return 4;
 e.observe(4,120000.,1000);if(e.presentationMinutes()<=0)return 5;
 std::cout<<"N1747 ETA bounds 5/5\n";
}
