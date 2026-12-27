#include "../../src/app_compare/WinAppReaderFenceWait.h"
#include <cassert>
#include <initializer_list>
using hypha::app_compare::waitForWinAppReader;
int main(){for (auto quantum:{1u,16u,31u}) {
 for(auto available:{0u,120u,500u,1800u}){unsigned t=0;bool r=waitForWinAppReader([&]{return t;},[]{return false;},[&]{return t>=available;},[&]{t+=quantum;});assert(r==(available<1500)); if(!r)assert(t>=1500&&t<1500+quantum);}
 unsigned t=0;assert(!waitForWinAppReader([&]{return t;},[&]{return t>=64;},[]{return false;},[&]{t+=quantum;}));assert(t<64+quantum);}
}
