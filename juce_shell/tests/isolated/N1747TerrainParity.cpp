#include "measure/AutoTerrainRaster.h"
#include <iostream>
#include <cstdint>
#include <cstring>
using namespace hypha::measure_face::plot::terrain_surface;
int main(){
 std::uint64_t hash=1469598103934665603ULL,count=0;
 auto mix=[&](std::uint32_t x){hash^=x;hash*=1099511628211ULL;};
 std::vector<Cell> mesh{
  Cell{{{1.,1.,.125f},{45.,1.,.75f},{1.,42.,.25f},{45.,42.,.9f}}},
  Cell{{{-8.,20.,.3f},{12.,14.,.5f},{-6.,65.,.6f},{13.,60.,.75f}}},
  Cell{{{37.,-7.,.5f},{70.,2.,.5f},{36.,24.,.25f},{69.,25.,.9f}}}
 };
 rasteriseAntialiased(mesh,64,64,[&](int x,int y,float l,float a){std::uint32_t v,w;std::memcpy(&v,&l,4);std::memcpy(&w,&a,4);mix(x);mix(y);mix(v);mix(w);++count;});
 std::cout<<count<<" "<<hash<<"\n";
}
