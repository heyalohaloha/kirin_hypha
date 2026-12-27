// N1752: exercise actual non-RT offset kernel with independent aperiodic signal
// and physical known delayed content. Not a proof of native clock admission.
#include "live_compare/LiveCompareOffset.cpp"
#include <iostream>
#include <iomanip>
#include <cmath>
#include <cstdint>
namespace lc=hypha::live_compare;
static float content(std::int64_t i) {
  // Deterministic changing-gain broadband analytic stimulus; not product corpus.
  auto x=static_cast<std::uint64_t>(i)+0x9e3779b97f4a7c15ULL;
  x=(x^(x>>30))*0xbf58476d1ce4e5b9ULL;x=(x^(x>>27))*0x94d049bb133111ebULL;x^=x>>31;
  const auto amplitude=.04+.16*(double((i%8191+8191)%8191)/8191.);
  return static_cast<float>(amplitude*(double(x>>40)/8388608.-1.));
}
int main(){
 int n=0,fail=0;
 std::cout<<"metric\tfixture\trate\tblock\texpected\tproduct\ttolerance\tstatus\tscope\n"<<std::setprecision(12);
 for(int rate:{44100,48000,96000,192000})for(int delay:{0,1,63,4096,48000}){
  auto reach=std::max(512,delay+256);
  constexpr int frames=32768;
  const double gain=std::pow(10.,-3.7/20.);
  std::vector<float> post(frames),pre(frames+2*reach);
  for(int i=0;i<frames;++i)post[i]=static_cast<float>(gain*content(i-delay));
  for(int i=0;i<(int)pre.size();++i)pre[i]=content(i-reach);
  const auto result=lc::estimateOffset(post,pre,reach);
  const bool ok=result.determined&&result.lagFrames==-delay;
  ++n;fail+=!ok;
  std::cout<<"lag\t"<<delay<<'\t'<<rate<<"\t"<<frames<<'\t'<<-delay<<'\t'<<result.lagFrames<<"\t0 samples\t"<<(ok?"PASS":"OUT")<<"\tactual non-RT estimator, determined="<<result.determined<<", peak="<<result.peak<<", dominance="<<result.dominance<<"\n";
  // Ambiguous no-signal / periodic source must not claim a unique proof.
  std::fill(post.begin(),post.end(),0.f);
  auto blank=lc::estimateOffset(post,pre,reach);
  const bool empty=!blank.determined;++n;fail+=!empty;
  std::cout<<"no_signal\t"<<delay<<'\t'<<rate<<"\t"<<frames<<"\t0\t"<<blank.determined<<"\t0\t"<<(empty?"PASS":"OUT")<<"\tactual estimator absence\n";
  // Proof must be based on observed content, not largest peak alone. Disjoint
  // independent generation is not made valid by same sample rate.
  for(int i=0;i<frames;++i)post[i]=content(i+5000000);
  auto unrelated=lc::estimateOffset(post,pre,reach);const bool none=!unrelated.determined;++n;fail+=!none;
  std::cout<<"unrelated\t"<<delay<<'\t'<<rate<<"\t"<<frames<<"\t0\t"<<unrelated.determined<<"\t0\t"<<(none?"PASS":"OUT")<<"\tactual estimator no unique evidence\n";
 }
 std::cerr<<n<<" rows "<<fail<<" outside\n";return fail?1:0;
}
