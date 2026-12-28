#include "measure/AutoTerrainRaster.h"
#include <limits>
#include <iostream>
using namespace hypha::measure_face::plot::terrain_surface;
int main(){
 unsigned written=0;
 auto write=[&](int x,int y,float l){
  if(x<0||y<0||x>=64||y>=64||!std::isfinite(l))std::exit(2);++written;
 };
 triangle({0,0,.5f},{32,0,.5f},{0,32,.5f},64,64,write);
 if(!written)return 1;
 const auto before=written;
 const double big=1e20;
 triangle({big,1,.5f},{big+1e15,32,.5f},{big,63,.5f},64,64,write);
 triangle({0,0,.5f},{std::numeric_limits<double>::quiet_NaN(),32,.5f},{0,32,.5f},64,64,write);
 triangle({0,0,.5f},{std::numeric_limits<double>::infinity(),0,.5f},{0,32,.5f},64,64,write);
 triangle({0,0,.5f},{32,0,std::numeric_limits<float>::quiet_NaN()},{0,32,.5f},64,64,write);
 if(written!=before)return 3;
 std::cout<<"N1747 terrain invalid/outside vertices do not invent pixels, ordinary "<<written<<" pixels\n";
}
