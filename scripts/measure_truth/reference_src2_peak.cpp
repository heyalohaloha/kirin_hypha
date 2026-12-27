#include "../../juce_shell/src/reference_audition/ReferencePeakCeiling.h"
#include <fstream>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <string>
using namespace hypha::reference_audition;
int main(int argc,char**argv){
 if(argc!=2)return 2;std::ifstream in(argv[1]);std::string line;std::getline(in,line);int pass=0,fail=0,over=0;
 while(std::getline(in,line)){
  std::stringstream row(line);std::string name,s,c;std::getline(row,name,'\t');std::getline(row,s,'\t');std::getline(row,c,'\t');double source=std::stod(s),converted=std::stod(c);
  for(double a:{-6.,-1.,-.3,0.,.5}){
   double ceiling=referencePeakCeiling(source,a,true);double old=referencePeakCeiling(source,a,false);
   double gain=std::max(0.,ceiling-source),oldGain=std::max(0.,old-source);
   // Above-zero original input is explicitly observed; it cannot be fixed by refusing a boost.
   bool policy=std::abs(ceiling-std::max(source,std::max(-1.,std::min(a,-.6))))<1e-12&&(source<=-.6||gain==0);
   bool originalOver=source>=0;bool below=converted+gain<0; if(originalOver)++over;else (policy&&below?pass:fail)++;
   std::cout<<std::setprecision(14)<<name<<'\t'<<a<<'\t'<<source<<'\t'<<converted<<'\t'<<oldGain<<'\t'<<converted+oldGain<<'\t'<<gain<<'\t'<<converted+gain<<'\t'<<(originalOver?"OBS-original-over":policy&&below?"PASS":"FAIL")<<'\n';
  }
 }
 std::cerr<<"pass="<<pass<<" fail="<<fail<<" original-over="<<over<<'\n';return fail?1:0;
}
