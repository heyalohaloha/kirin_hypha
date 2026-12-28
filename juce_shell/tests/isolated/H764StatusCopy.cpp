#include "../../src/app_compare/AppMatchStatusCopy.h"
#include <iostream>
using namespace hypha::app_compare;
int main(){
 PostAppSnapshot s{};s.generation=88;s.selectedPid=15;s.twoMix=s.hostLive=true;s.phase=PostAppSnapshot::Phase::ready;
 AppMatchStatusCopy c;c.observe(s);s.phase=PostAppSnapshot::Phase::matching;s.matchPercent=45;c.observe(s);
 s.phase=PostAppSnapshot::Phase::listening;s.matchPercent=100;s.dawSignal=s.appSignal=s.appFrameReceived=s.hearingApp=true;
 s.originalWindowTicksPerSource=matchWindowTicks;s.initialAppGainKnown=true;s.initialAppGainDb=3.2f;c.observe(s);
 auto a=c.currentAmount(s);bool first=a.key&&a.db==3.2f;
 s.monitorLimited=true;s.peakShortfallDb=0.f;
 auto b=c.currentAmount(s);
#ifdef H764_LEGACY
 auto blocked=c.currentAmount(s);
#else
 AppProtectionDisplay protection;protection.levelKey="Loud parts reduced by %1 dB";auto blocked=c.currentAmount(s,protection);
#endif
 bool same=b.key&&a.db==b.db&&a.signedGain==b.signedGain;
 bool hidden=!blocked.key;
 c.rematchRequested(s,s.generation,s.selectedPid);auto before=c.currentAmount(s);
 s.rematchMeasuring=true;s.rematchPercent=45;c.observe(s);
 if(c.currentAmount(s).key||!presentsAudibleApp(s))return 2;
 s.rematchMeasuring=false;s.rematchFinished=true;s.monitorLimited=false;s.initialAppGainDb=2.7f;c.observe(s);
 auto after=c.currentAmount(s);bool rematch=!before.key&&after.key&&after.db==2.7f;
 std::cout<<"initial_gain_published\t"<<first<<"\nraw_not_display_predicate\t"<<same<<"\nprotection_display_suppresses_amount\t"<<hidden<<'\n'<<"rematch_before_hidden_after_same_producer\t"<<rematch<<'\n';
 return first&&same&&hidden&&rematch?0:1;
}
