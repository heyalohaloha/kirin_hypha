#include "../../src/live_compare/LiveCompareSession.h"
#include "../../src/reference_audition/ReferenceHeldAttenuation.h"
#include <iostream>
#include <cmath>
using namespace hypha::live_compare;
using hypha::reference_audition::HeldAttenuation;
int main(){
 int fails=0;
 auto out=[&](const char* path,bool ok){std::cout<<path<<'\t'<<(ok?"PASS":"FAIL")<<'\n';if(!ok)++fails;};
 {GainRamp x;x.configure(48000);x.settle(.5f);for(int i=0;i<1200;i++)x.next(1.f);float mid=x.next(1.f);x.configure(INFINITY);float after=x.next(1.f);bool ok=after>mid&&after-mid<.001f; x.configure(96000);float step=x.next(1.f);ok&=step>after&&step-after<.001f;for(int i=0;i<2400;i++)x.next(1.f);ok&=x.settledAt(1.f);out("GainRamp_mid_return_invalid_valid",ok);}
 {PostLevel x;x.configure(48000);x.jump(.5f);for(int i=0;i<6000;i++)x.next(1.f);float mid=x.value();x.configure(INFINITY);float after=x.next(1.f);bool ok=after>mid&&after-mid<.001f;x.configure(96000);float step=x.next(1.f);ok&=step>after&&step-after<.001f;for(int i=0;i<24000;i++)x.next(1.f);ok&=x.value()==1.f;out("PostLevel_mid_return_invalid_valid",ok);}
 {HeldAttenuation x;juce::AudioBuffer<float>a(1,1);x.prepare(48000);x.hold(-6.020599913);for(int i=0;i<4800;i++){a.getWritePointer(0)[0]=1.f;x.apply(a,true,true);}x.requestReturn();
  auto next=[&](){a.getWritePointer(0)[0]=1.f;x.apply(a,true,true);return a.getSample(0,0);};for(int i=0;i<6000;i++)next();float mid=next();x.prepare(INFINITY);float after=next();bool ok=after>mid&&after-mid<.001f; x.prepare(96000);float step=next();ok&=step>after&&step-after<.001f;for(int i=0;i<24000;i++)step=next();ok&=step==1.f;out("HeldAttenuation_mid_return_invalid_valid",ok);}
 {GuardRecovery x;x.configure(48000);x.observe(RecoveryReason::nonFinite,32);for(int i=0;i<1200;i++)x.observe(RecoveryReason::none,1);
#ifdef H763_OLD_UNSAFE_CAST
  // Old non-finite integer conversion is undefined: use finite zero here, still invalid.
  x.configure(0);
#else
  x.configure(INFINITY);
#endif
  bool ok=x.observe(RecoveryReason::none,1)==RecoveryReason::nonFinite;x.configure(96000);int n=0;for(;n<5000;n++)if(x.observe(RecoveryReason::none,1)==RecoveryReason::none)break;ok&=n>=2450&&n<=2470;out("GuardRecovery_mid_episode_invalid_valid",ok);}
 {PostLevel x;x.configure(48000);x.jump(.5f);x.bypass();float v=x.next(.5f);out("PostLevel_bypass_reapply",v>.99f&&v<1.f);}
 {HeldAttenuation x;juce::AudioBuffer<float>a(1,1);x.prepare(48000);x.hold(-6.020599913);for(int i=0;i<4800;i++){a.getWritePointer(0)[0]=1.f;x.apply(a,true,true);}a.getWritePointer(0)[0]=.25f;bool bypass=x.apply(a,false,true);bool ok=!bypass&&a.getSample(0,0)==.25f;x.requestReturn();a.getWritePointer(0)[0]=.25f;x.apply(a,false,true);ok&=a.getSample(0,0)==.25f;a.getWritePointer(0)[0]=.25f;x.apply(a,true,true);ok&=a.getSample(0,0)==.25f;out("HeldAttenuation_bypass_offline_return",ok);}
 std::cerr<<"failures="<<fails<<'\n';return fails?1:0;
}
