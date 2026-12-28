#include "../../src/app_compare/AppMatchPresentation.h"
#include "../../src/app_compare/DirectAppVolumeDisplay.h"
#include "../../src/HyphaDisplayDecimal.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <iomanip>
#include <string>
#include <vector>
using namespace hypha::app_compare;
using hypha::display_decimal::rounded;
PostAppSnapshot current(){
 PostAppSnapshot s; s.generation=17;s.selectedPid=44;s.phase=PostAppSnapshot::Phase::listening;s.twoMix=true;
 s.hostLive=s.dawSignal=s.appSignal=s.hearingApp=s.appFrameReceived=s.initialAppGainKnown=true;
 s.matchPercent=100;s.originalWindowTicksPerSource=matchWindowTicks;return s;
}
#ifdef H764_LEGACY
inline bool hasAcceptedInitialShortfall (const PostAppSnapshot& s){return matchDisplay(s)==MatchDisplay::current&&s.matchShortfallDb>.5f;}
// Exact old presentation predicates, before validity and hold were introduced.
// Deliberately not a shadow implementation of the new producer.
enum class AppProtectionReason { none, peak, loudness };
struct AppProtectionFacts {bool peakLossValid=false;AppProtectionReason reason=AppProtectionReason::none;uint64_t generation=0,epoch=0;};
struct AppProtectionDisplay{const char* levelKey=nullptr;const char* reasonKey=nullptr;const char* nextKey=nullptr;float db=0.f;bool emphasize=false,held=false;};
inline bool appProtectionActionNeedsOwnLine(const AppProtectionDisplay&,int,int){return false;}
struct AppProtectionHistory{AppProtectionDisplay observe(const PostAppSnapshot& s,DawPlaybackView,AppProtectionFacts,double){
 if(s.monitorLimited&&s.hearingApp)return {"Output limited","APP protection active (peak ceiling -1 dBTP).",nullptr,0.f,true,false};
 if(s.hearingApp&&s.peakShortfallDb>.5f)return {"Loud parts %1 dB quieter",nullptr,nullptr,s.peakShortfallDb,true,false};
 return {};
}};
#endif
int fails=0,total=0;
void check(const char* name,bool ok){std::cout<<name<<'\t'<<(ok?"PASS":"FAIL")<<'\n';++total;fails+=!ok;}
int main(){
 const auto playing=DawPlaybackView::playing,stopped=DawPlaybackView::stopped;
 AppProtectionFacts facts{true,AppProtectionReason::peak,17,101};
 AppProtectionHistory h;auto s=current();
 s.monitorLimited=true;s.peakShortfallDb=.1f; check("before_valid_no_mark",h.observe(s,playing,{},0).levelKey==nullptr);
 check("valid_point_one_raw_true_no_mark",h.observe(s,playing,facts,1).levelKey==nullptr);
 s.peakShortfallDb=.05f;check("valid_under_point_one_raw_true_no_mark",h.observe(s,playing,facts,1.5).levelKey==nullptr);
 s.peakShortfallDb=.5f;check("exact_boundary_no_mark",h.observe(s,playing,facts,2).levelKey==nullptr);
 s.monitorLimited=false;s.peakShortfallDb=.51f;auto p=h.observe(s,playing,facts,3);
 check("just_over_half_numeric_even_raw_false",p.levelKey&&p.db==.51f&&p.nextKey==nullptr&&p.reasonKey&&p.emphasize);
 s.peakShortfallDb=3.f;p=h.observe(s,playing,facts,4);
 check("exact_three_no_next",p.levelKey&&p.db==3.f&&p.nextKey==nullptr);
 s.peakShortfallDb=3.1f;p=h.observe(s,playing,facts,5);
 check("over_three_one_step_no_extra_color",p.levelKey&&p.db==3.1f&&p.nextKey&&std::string(p.nextKey)=="Lower the app volume, then match levels again."&&p.emphasize);
 check("300x200_logic_action_when_rows_do_not_fit",appProtectionActionNeedsOwnLine(p,22,64));
 check("600x400_logic_action_when_rows_do_not_fit",appProtectionActionNeedsOwnLine(p,45,64));
 check("600x400_logic_keep_rows_when_fit",!appProtectionActionNeedsOwnLine(p,100,64));
 s.peakShortfallDb=.4f;p=h.observe(s,playing,facts,1000);
 check("hold_starts_last_db",p.held&&p.db==3.1f&&p.reasonKey==nullptr);
 p=h.observe(s,playing,facts,3999.999);check("hold_under_3_seconds",p.held&&p.db==3.1f);
 p=h.observe(s,playing,facts,4000);check("hold_exact_3_seconds_clears",p.levelKey==nullptr);
 s.peakShortfallDb=1.f;h.observe(s,playing,facts,5000);s.peakShortfallDb=.4f;h.observe(s,playing,facts,5100);
 s.peakShortfallDb=.8f;h.observe(s,playing,facts,5200);s.peakShortfallDb=0;p=h.observe(s,playing,facts,5300);
 check("new_peak_restarts_hold",p.held&&p.db==.8f); check("restart_expires_at_3_seconds",h.observe(s,playing,facts,8300).levelKey==nullptr);
 // A separately confirmed reason is not a peak loss and never uses raw flag as evidence.
 facts.reason=AppProtectionReason::loudness;p=h.observe(s,playing,facts,8400);
 check("loudness_reason_not_peak_number",p.levelKey&&std::string(p.levelKey)=="Listening protection: limited at +10 LU"&&!p.emphasize&&p.db==0.f);
 facts.reason=AppProtectionReason::peak;
 s.peakShortfallDb=.8f;h.observe(s,playing,facts,9000);
 s.peakShortfallDb=.1f;h.observe(s,playing,facts,9010);
 check("invalid_after_hold_clears",h.observe(s,playing,{},9020).levelKey==nullptr);
 for(int g=0;g<11;g++){
  h={};s=current();s.peakShortfallDb=4.f;h.observe(s,playing,facts,10000);s.peakShortfallDb=.1f;
  auto f=facts;auto t=playing;
  switch(g){case 0:s.dawSignal=false;break;case 1:s.appSignal=false;break;case 2:t=stopped;break;case 3:s.hostLive=false;break;
   case 4:s.pendingReturnEpoch=99;break;case 5:s.directVolume=PostAppSnapshot::DirectVolume::unlowered;break;case 6:s.matchPaused=true;break;
   case 7:f.epoch=102;break;case 8:f.generation=18;break;case 9:s.selectedPid=45;break;case 10:s.appOutputUnconfirmed=true;break;}
  check(("stale_or_ineligible_"+std::to_string(g)).c_str(),h.observe(s,t,f,10010).levelKey==nullptr);
 }
 // Initial shortage persists as a historical accepted match, independent of current audio.
 s=current();s.matchShortfallDb=1.4f;check("initial_shortfall_current",hasAcceptedInitialShortfall(s));
 s.dawSignal=false;s.hostLive=false;check("initial_shortfall_same_generation_not_current_input",hasAcceptedInitialShortfall(s));
 s.generation=0;check("initial_shortfall_generation_absent",!hasAcceptedInitialShortfall(s));
 s=current();s.matchShortfallDb=1.4f;s.matchPercent=80;check("initial_shortfall_new_measurement_unaccepted",!hasAcceptedInitialShortfall(s));
 // The level row belongs to the rematch even when the previous volume change has been verified.
 for (bool queued : {false, true})
 for (bool updated : {false, true})
 for (auto volume : {PostAppSnapshot::DirectVolume::handedOff, PostAppSnapshot::DirectVolume::confirmed})
 {
    s=current();s.directVolume=volume;
    if(updated)s.directLevelWindow={{17,4,4,2,4,5,matchWindowTicks}};
    s.rematchQueued=queued;s.rematchMeasuring=!queued;
    const auto shown=directAppVolumeDisplay(s,true,true);
    check("rematch_owns_volume_row",!shown.updated&&!shown.level);
    check("confirmed_direct_sound_warns",bool(shown.heading)==(volume==PostAppSnapshot::DirectVolume::confirmed));
    s.directVolume=PostAppSnapshot::DirectVolume::unlowered;
    const auto warning=directAppVolumeDisplay(s,true,true);
    check("cannot_lower_warns",warning.heading&&warning.level&&!warning.updated);
    s.directVolume=volume;s.rematchQueued=s.rematchMeasuring=false;
    const auto after=directAppVolumeDisplay(s,true,true);
    check("volume_after_rematch",after.level&&after.updated==updated);
 }
 // Legacy static rounding is still product policy; correction comes from producer scalar.
 double maxErr=0,maxPublished=0;int n=0;
 for(double d=-60;d<=24.000001;d+=.001){float scalar=float(std::pow(10.,d/20.));float delivered=20.f*std::log10(scalar);double actual=20*std::log10(double(scalar));double text=rounded(delivered,1);maxErr=std::max(maxErr,std::abs(text-actual));maxPublished=std::max(maxPublished,std::abs(text-double(delivered)));++n;}
 // Float producer's representation can sit one ULP adjacent to half; report actual measured margin separately.
 std::cout<<"round_sample_count\t"<<n<<"\nmax_round_abs_db\t"<<std::setprecision(12)<<maxErr<<'\n'<<"max_round_published_abs_db\t"<<maxPublished<<'\n';
 check("rounded_published_db",maxPublished<=.05+1e-12);
 check("rounded_actual_scalar_with_float_publication",maxErr<=.05001);
 std::cout<<"total\t"<<total<<"\nfails\t"<<fails<<'\n';return fails?1:0;
}
