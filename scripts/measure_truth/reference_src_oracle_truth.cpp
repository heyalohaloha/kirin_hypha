#define main source_truth_main
#include "reference_src_truth.cpp"
#undef main
// Independent long 8th-order cosine windowed sinc, no product coefficient/kernel calls.
double longSinc(int sr,int hr,int f,int64_t output,int ch){
 constexpr int half=2048;
 const long double pi=3.14159265358979323846264338327950288L;
 const long double x=static_cast<long double>(output)*sr/hr;
 const auto center=static_cast<int64_t>(std::floor(x));
 const long double cutoff=std::min(1.L,static_cast<long double>(hr)/sr);
 long double value=0,sum=0;
 for(int tap=-half+1;tap<=half;++tap){
  const auto p=center+tap;const long double d=x-p;
  const auto z=pi*cutoff*d;
  const auto k=std::abs(z)<1e-18L?cutoff:cutoff*std::sin(z)/z;
  const auto window=std::pow(std::cos(pi*d/(2*half)),8);
  const auto w=k*window;
  sum+=w;
  const auto pcm=static_cast<float>(.5*std::sin(double(2*pi*f*p/sr)+(ch?.7:0)));
  if(p>=0&&p<sr*3)value+=w*pcm;
 }
 return double(value/sum);
}
int main(){
 int pass=0,fail=0;
 for(int sr:{44100,48000,88200,96000,176400,192000})for(int hr:{44100,48000,88200,96000,176400,192000})if(sr!=hr)
 for(int f:{1000,10000,15000,19000,20000}){
  ToneReader rd(sr,2,f);juce::AudioBuffer<float> out,scratch;
  const auto pos=hr+123;bool ok=readReferenceVisualAudio(rd,pos,17,hr,2,out,scratch);
  double err=0;
  for(int i=0;i<17;++i)for(int ch=0;ch<2;++ch)
   err=std::max(err,std::abs(out.getSample(ch,i)-longSinc(sr,hr,f,pos+i,ch)));
  double db=20*std::log10(std::max(err,1e-30));
  ok &= db < -120;
  (ok?pass:fail)++;
  std::cout<<sr<<'/'<<hr<<'/'<<f<<'\t'<<-120<<'\t'<<std::setprecision(12)<<db<<'\t'<<(ok?"PASS":"FAIL")<<'\n';
 }
 std::cerr<<"pass="<<pass<<" fail="<<fail<<'\n';return fail?1:0;
}
