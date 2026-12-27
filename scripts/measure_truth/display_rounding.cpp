#include "HyphaDisplayDecimal.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <limits>
#include <locale>
// Historical JUCE String(double, decimals) StackArrayStream::writeDouble
// uses classic-locale ostream fixed as in juce_String.cpp:449–467. Test the
// numerical conversion; native String/UI accessibility integration separate.
static std::string text(double x,int places) {
 std::ostringstream s;s.imbue(std::locale::classic());s<<std::fixed<<std::setprecision(places)<<x;return s.str();
}
int main(int argc,char**argv){
 if(argc!=2)return 2;bool old=std::string(argv[1])=="old";
 int total=0,fail=0;
 std::cout<<"metric\tfixture\trate\tblock\texpected\tproduct\ttolerance\tstatus\tscope\n";
 for(int places:{1,2})for(int whole=-120;whole<=24;++whole)for(int sign:{-1,1}){
  // Exact intended decimal half boundary, via integer decimal text.
  const int scale=places==1?10:100;
  for(int rem:{0,1,scale-1}){
   const int number=std::abs(whole)*scale+rem;
   const double midpoint=(number+.5)/scale*sign;
   for(int side:{-1,0,1}){
    // Clearly on either side without conflating an adjacent binary representation with exact decimal intent.
    double value=midpoint+side*1e-9;
    const double want=sign*(number+(side*sign>=0?1:0))/double(scale);
    const auto converted=old?value:hypha::display_decimal::rounded(value,places);
    const auto actual=text(converted,places);
    const auto expected=text(want,places);
    bool ok=actual==expected || (want==0. && std::stod(actual)==0.);
    ++total;fail+=!ok;
    std::cout<<"display\t"<<std::setprecision(17)<<value<<"\t-\t"<<places<<'\t'<<expected<<'\t'<<actual<<"\texact decimals\t"<<(ok?"PASS":"OUT")<<"\t"<<(old?"legacy stream conversion, source equivalence":"actual shared decimal kernel + stream")<<'\n';
   }
  }
 }
 if (!old) for(int places:{1,2})for(int n=0;n<12000;n+=7){
  const double scale=places==1?10.:100.;
  const double tie=(n+.5)/scale;
  for(int sign:{-1,1})for(int side:{-1,1}){
   const double x=std::nextafter(tie,side<0?0.:std::numeric_limits<double>::infinity())*sign;
   const double expect=sign*(n+(side>0))/scale;
   const double actual=hypha::display_decimal::rounded(x,places);
   const bool ok=actual==expect;
   ++total;fail+=!ok;
   std::cout<<"adjacent\t"<<std::setprecision(17)<<x<<"\t-\t"<<places<<'\t'<<expect<<'\t'<<actual<<"\texact\t"<<(ok?"PASS":"OUT")<<"\tadjacent IEEE input\n";
  }
 }
 std::cerr<<total<<" checked; "<<fail<<" outside\n";return fail?1:0;
}
