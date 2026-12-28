#include "../../src/live_compare/LiveCompareSession.h"
#include "../../src/reference_audition/ReferenceHeldAttenuation.h"
#include <iostream>
#include <limits>
#include <iomanip>
#include <array>
#include <vector>
using namespace hypha::live_compare;
using hypha::reference_audition::HeldAttenuation;
static double err(float x){return x>0?std::abs(20*std::log10(double(x))):999;}
int failures=0;
void line(const char* path,const char* invalid,int known,const char* phase,double frames,double expected,double endpoint,bool ok){
 std::cout<<path<<'\t'<<invalid<<'\t'<<known<<'\t'<<phase<<'\t'<<frames<<'\t'<<expected<<'\t'<<err(float(endpoint))<<'\t'<<(ok?"PASS":"FAIL")<<'\n';if(!ok)++failures;
}
int main(){
 std::cout<<std::setprecision(10)<<"path\tinvalid_rate\tlast_valid\tphase\tframes\texpected\tend_abs_db\tresult\n";
 const std::array<std::pair<const char*,double>,6> bad={{{"NaN",NAN},{"Inf",INFINITY},{"zero",0.0},{"negative",-48000.},{"below",7999.},{"above",384001.}}};
 for(auto [name,value]:bad)for(int known:{0,96000}){
  int r=known?known:48000;
  {PostLevel x;if(known)x.configure(known);x.jump(.5f);x.configure(value);int n=0;while(x.value()<1.f&&n<r){x.next(1.f);++n;}line("PostLevel",name,known,"invalid",n,r*.25,x.value(),std::abs(n-r*.25)<r*.001&&err(x.value())<.01);
   x.jump(.5f);x.configure(44100);n=0;while(x.value()<1.f&&n<44100){x.next(1.f);++n;}line("PostLevel",name,known,"valid_again",n,11025,x.value(),std::abs(n-11025)<45&&err(x.value())<.01);}
  {GainRamp x;if(known)x.configure(known);x.settle(.5f);x.configure(value);int n=0;while(!x.settledAt(1.f)&&n<r){x.next(1.f);++n;}line("GainRamp",name,known,"invalid",n,r*.05,x.next(1.f),std::abs(n-r*.05)<=1&&x.settledAt(1.f));
   x.configure(44100);x.settle(.5f);n=0;while(!x.settledAt(1.f)&&n<44100){x.next(1.f);++n;}line("GainRamp",name,known,"valid_again",n,2205,x.next(1.f),n==2205&&x.settledAt(1.f));}
  // GuardRecovery's rate conversion must be guarded before invalid values are supplied.
  {GuardRecovery x;if(known)x.configure(known);
   bool skipped=false;
#ifdef H763_OLD_UNSAFE_CAST
   if(!std::isfinite(value))skipped=true;else x.configure(value);
#else
   x.configure(value);
#endif
   int n=0;
   if(skipped)line("GuardRecovery",name,known,"invalid_not_run_undefined",0,r*.05+32,0.,false);
   else {x.observe(RecoveryReason::nonFinite,32);while(n<r){++n;if(x.observe(RecoveryReason::none,1)==RecoveryReason::none)break;}line("GuardRecovery",name,known,"invalid",n,r*.05+32,1.,n==r*.05+32);}
   x.configure(44100);x.observe(RecoveryReason::nonFinite,32);n=0;while(n<44100){++n;if(x.observe(RecoveryReason::none,1)==RecoveryReason::none)break;}line("GuardRecovery",name,known,"valid_again",n,2237,1.,n==2237);}
  {HeldAttenuation x;if(known)x.prepare(known);x.hold(-6.020599913);juce::AudioBuffer<float>a(1,1);for(int n=0;n<r;n++){a.getWritePointer(0)[0]=1.f;x.apply(a,true,true);}x.requestReturn();x.prepare(value);int n=0;float out=.5f;while(n<r&&out<1.f){a.getWritePointer(0)[0]=1.f;x.apply(a,true,true);out=a.getSample(0,0);++n;}line("HeldAttenuation",name,known,"invalid",n,r*.25,out,std::abs(n-r*.25)<r*.001&&err(out)<.01);
   x.prepare(44100);x.hold(-6.020599913);for(int j=0;j<44100;j++){a.getWritePointer(0)[0]=1.f;x.apply(a,true,true);}x.requestReturn();n=0;out=.5f;while(n<44100&&out<1.f){a.getWritePointer(0)[0]=1.f;x.apply(a,true,true);out=a.getSample(0,0);++n;}line("HeldAttenuation",name,known,"valid_again",n,11025,out,std::abs(n-11025)<45&&err(out)<.01);}
 }
 std::cerr<<"failures="<<failures<<'\n'; return failures?1:0;
}
