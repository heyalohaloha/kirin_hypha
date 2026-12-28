// Isolated runner for the supervisor's AppMonitor API, no build/GUI on main Mac.
#include "../../src/app_compare/AppCompareMonitor.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>
using hypha::app_compare::AppMonitor;
using hypha::app_compare::AppLookaheadLimiter;
struct Reader { const float* at; float sample(int i) const noexcept { return at[i]; } };
int main(int argc,char** argv){
 if(argc!=5){std::cerr<<"usage rate block input_f32le output_f32le\n";return 2;}
 try{
  unsigned rate=std::stoul(argv[1]);int block=std::stoi(argv[2]);
  if(!rate||block<1||block>2048)throw std::runtime_error("rate/block");
  std::ifstream f(argv[3],std::ios::binary|std::ios::ate);if(!f)throw std::runtime_error("input");
  auto bytes=f.tellg();if(bytes<=0||static_cast<long long>(bytes)%8)throw std::runtime_error("length");
  std::vector<float> in(static_cast<size_t>(bytes)/sizeof(float)),out;
  f.seekg(0);f.read(reinterpret_cast<char*>(in.data()),bytes);if(!f)throw std::runtime_error("read");
  auto m=std::make_unique<AppMonitor<4096>>();m->configure(rate);
  for(size_t k=0;k<in.size()/2;){
   const int n=static_cast<int>(std::min<size_t>(block,in.size()/2-k));
   m->inspect(Reader{in.data()+2*k},n,2,1.0f,1.0e9,false,true);
   for(int i=0;i<n;++i)for(int ch=0;ch<2;++ch)out.push_back(m->output(ch,i));k+=n;
  }
  std::vector<float> tail(AppLookaheadLimiter::maxDelay*2);const int n=m->drain(tail.data(),2);
  const int delay=m->delaySamples();if(n!=delay||delay<0||static_cast<size_t>(delay)*2>out.size())throw std::runtime_error("delay");
  out.insert(out.end(),tail.begin(),tail.begin()+n*2);out.erase(out.begin(),out.begin()+delay*2);
  if(out.size()!=in.size())throw std::runtime_error("output length");
  std::ofstream o(argv[4],std::ios::binary);o.write(reinterpret_cast<const char*>(out.data()),out.size()*sizeof(float));
  if(!o)throw std::runtime_error("write");std::cout<<"rate="<<rate<<" block="<<block<<" delay="<<delay<<" frames="<<out.size()/2<<'\n';
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}return 0;
}
