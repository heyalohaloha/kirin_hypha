#include <juce_core/juce_core.h>
#include "live_compare/LiveCompareMatch.cpp"
#include "live_compare/LiveCompareGainRamp.h"
#include "reference_audition/ReferenceTrackingGain.cpp"
#include "reference_audition/ReferenceMatchBasis.h"
#include "hn1751-blind-plan.h"
#include "app_compare/AppMatchStatusCopy.h"
#include <fstream>
#include <sstream>
#include <iostream>
#include <iomanip>
#include <array>
namespace lc=hypha::live_compare;
namespace ra=hypha::reference_audition;
namespace app=hypha::app_compare;
constexpr double eps=.1;
static app::AppMatchStatusCopy::Amount observe(double gain,double deficit) {
 app::PostAppSnapshot s{};
 s.generation=88;s.selectedPid=15;s.twoMix=s.hostLive=true;
 s.phase=app::PostAppSnapshot::Phase::ready;
 app::AppMatchStatusCopy c;c.observe(s);
 s.phase=app::PostAppSnapshot::Phase::matching;s.matchPercent=45;c.observe(s);
 s.phase=app::PostAppSnapshot::Phase::listening;s.matchPercent=100;
 s.dawSignal=s.appSignal=s.appFrameReceived=s.hearingApp=true;
 s.originalWindowTicksPerSource=app::matchWindowTicks;s.initialAppGainKnown=true;
 s.initialAppGainDb=static_cast<float>(gain);s.matchShortfallDb=static_cast<float>(deficit);
 c.observe(s);return c.currentAmount(s);
}
int main(int argc,char**argv){
 if(argc!=2)return 2;std::ifstream fin(argv[1]);if(!fin)return 2;
 std::string line;std::getline(fin,line);
 std::cout<<"metric\tfixture\trate\tblock\texpected\tproduct\ttolerance\tstatus\tscope\n"<<std::setprecision(12);
 int checked=0,fail=0;
 auto row=[&](const std::string& role,const std::string& name,int rate,double want,double actual,const char* scope){
  bool pass=std::isfinite(actual)&&std::abs(want-actual)<=eps;
  ++checked;fail+=!pass;
  std::cout<<role<<'\t'<<name<<'\t'<<rate<<"\t-\t"<<want<<'\t'<<actual<<"\t0.1\t"<<(pass?"PASS":"OUT")<<'\t'<<scope<<'\n';
 };
 while(std::getline(fin,line)){
  std::istringstream s(line);std::vector<std::string> a;std::string f;
  while(std::getline(s,f,'\t'))a.push_back(f);if(a.size()!=11)return 3;
  int rate=std::stoi(a[0]);auto name=a[1]+":"+a[2];double lA=std::stod(a[3]),lB=std::stod(a[4]),pA=std::stod(a[5]),pB=std::stod(a[6]);
  unsigned ticks=std::stoul(a[7]), ga=std::min(ticks,(unsigned)std::stoul(a[8])),gb=std::min(ticks,(unsigned)std::stoul(a[9]));
  // Independent facts may be unavailable under absolute gate. Do not fabricate matching.
  if(!std::isfinite(lA)||!std::isfinite(lB)){
   const auto p=app::planMatch({lA,pA,ticks,ga,7},{lB,pB,ticks,gb,7},7);
   row("APP unavailable",name,rate,1,p.status==app::MatchStatus::waiting,"actual APP admission");
   for(auto role:{"LISTEN","REF A","REF B","REF C","REF V","BLIND"})std::cout<<role<<'\t'<<name<<'\t'<<rate<<"\t-\tmissing\t未実行\t-\tUNVERIFIED\tgate must be proven in actual Rust/native input\n";
   continue;
  }
  const double exact=lA-lB;
  // B-only peak guard retains existing louder input ceiling outside -1.
  const double existingCeiling=std::max({-1.,pA,pB});
  if(pA<=-1&&pB<=-1){
   const double ideal=std::min(exact,-1.-pB);
   lc::MatchResult m;m.failure=lc::MatchFailure::none;m.measuredDb=exact;m.prePeakDbtp=pB;m.postPeakDbtp=pA;m.ceilingDbtp=existingCeiling;
   auto plan=lc::planMatch(m,0.);
   row("LISTEN gain",name,rate,ideal,plan.preGainDb,"actual plan; approval alternative not automatic");
   row("LISTEN residual",name,rate,exact-ideal,plan.neededPreGainDb-plan.preGainDb,"actual plan residual");
   lc::GainRamp gain;gain.configure(rate);gain.settle(static_cast<float>(std::pow(10.,plan.preGainDb/20.)));
   double recovered=20*std::log10(double(gain.next(static_cast<float>(std::pow(10.,plan.preGainDb/20.)))));
   row("LISTEN ramp settled",name,rate,ideal,recovered,"actual ramp only, renderer native missing");
   auto follow=lc::followStep(m,0.,plan.preGainDb,existingCeiling,plan.preGainDb,pB);
   row("LISTEN repeat follow",name,rate,ideal,follow.action==lc::FollowAction::move?follow.preGainDb:plan.preGainDb,"actual same-facts repeat");
  }else std::cout<<"LISTEN\t"<<name<<'\t'<<rate<<"\t-\t-1 ceiling\t"<<existingCeiling<<"\t-\tPOLICY\tpreexisting input exceeds -1; preserve source contract\n";
  // REFERENCE A is unchanged; actual ramp unity check is not routing evidence.
  ra::TrackingGainRamp aRamp;aRamp.settle(1.f);row("REF A gain",name,rate,0.,20*std::log10(double(aRamp.next(1.f,rate/20))),"actual ramp unity; native route not tested");
  for(auto role:{"REF B","REF C","REF V"}){
    const double ideal=std::min(exact,std::max(0.,existingCeiling-pB));
    const double shortfall=ra::referencePeakShortfallDb(exact,pB,pA,0.);
    const double applied=exact-shortfall;
    row(std::string(role)+" gain",name,rate,ideal,applied,"shared actual reference ceiling helper, distinct UI role unverified");
    row(std::string(role)+" residual",name,rate,exact-ideal,shortfall,"actual reference ceiling helper");
    ra::TrackingGainRamp ramp;ramp.settle(static_cast<float>(std::pow(10.,applied/20.)));
    auto linear=ramp.next(static_cast<float>(std::pow(10.,applied/20.)),rate/20);
    row(std::string(role)+" ramp",name,rate,ideal,20*std::log10(double(linear)),"actual ramp settle; audio result native missing");
  }
  auto blind=ra::planRuntimeV2BlindGain(exact,pA,pB);
  const bool mustApprove=exact>0&&pB+exact>existingCeiling+1e-9;
  row("BLIND approval",name,rate,mustApprove,blind.lowerAApprovalRequired,"actual blind gain plan; no approval executed");
  row("BLIND gain need",name,rate,exact,blind.bGainDb,"actual plan, awaiting authorization distinguished");
  // On approving, product lifecycle attenuates A by the full requested gain;
  // before it cannot sound B. Check plan field, not invented approved audio.
  row("BLIND lower A",name,rate,mustApprove?exact:0.,blind.requiredAAttenuationDb,"actual approval amount");
  auto ap=app::planMatch({lA,pA,ticks,ga,11},{lB,pB,ticks,gb,11},11);
  if(ticks!=100||ga<30||gb<30){
   row("APP wait",name,rate,1,ap.status==app::MatchStatus::waiting,"actual APP admission (window/gate)");
  }else{
   double ideal=std::min(exact,-1.-pB),needed=exact-ideal;
   row("APP gain",name,rate,ideal,ap.targetDb,"actual APP plan");
   row("APP ceiling residual",name,rate,needed,ap.shortfallDb(),"actual APP measured deficit");
   app::MatchSlew slew;bool prepared=slew.prepare(ap,11);
   row("APP output gain",name,rate,ideal,prepared?slew.gainDb:999.,"actual MatchSlew; native route missing");
  }
 }
 // The exact below-.5 dB cases isolate the product's old hidden deficit.
 for(double shortage:{.1,.2,.3,.4,.49,.5,.51,1.0}){
  auto plan=app::planMatch({-10.,-5.,100,100,8},{-13.,-4.+shortage,100,100,8},8);
  row("APP near-ceiling residual","synthetic:"+std::to_string(shortage),48000,shortage,plan.shortfallDb(),"actual plan");
  auto amount=observe(plan.targetDb,plan.shortfallDb());
  row("APP presented amount","synthetic:"+std::to_string(shortage),48000,shortage>0.5?shortage:plan.targetDb,
      amount.key?amount.db:999.,"actual presentation, <=0.5 gain by approved policy");
  row("APP amount kind","synthetic:"+std::to_string(shortage),48000,shortage<=0.5,amount.key&&amount.signedGain,"actual half-dB UI policy");
 }
 // Supervisor-approved 11:04 policy: raw ceiling deficit is always present
 // but APP only describes it beyond 0.5 dB. REFERENCE display is >0.05,
 // attenuation prompt >0.5. Record float/double and both signs separately.
 for(double value:{0.,.049,.05,.051,.1,.49,.5,.500001,.51,1.0})for(int sign:{-1,1})for(bool inputFloat:{false,true}){
   const double signedValue=sign*value;
   const double pB=inputFloat?double(float(-4.+signedValue)):-4.+signedValue;
   const double raw=std::max(0.,3.-(-1.-pB));
   const std::string label="boundary:"+std::to_string(sign*value)+(inputFloat?":f32":":f64");
   const auto appPlan=app::planMatch({-10.,-5.,100,100,11},{-13.,pB,100,100,11},11);
   auto appAmount=observe(appPlan.targetDb,appPlan.shortfallDb());
   const bool appShown=raw>0.5;
   row("APP raw",label,48000,raw,appPlan.shortfallDb(),"actual plan raw");
   row("APP state",label,48000,!appShown,appPlan.status==app::MatchStatus::ready,"actual half-dB admission");
   row("APP displayed amount kind",label,48000,appShown,appAmount.key&&!appAmount.signedGain,"actual approved half-dB UI");
   row("APP gain value",label,48000,appShown?raw:appPlan.targetDb,appAmount.key?appAmount.db:999.,"actual amount to shared formatter");
   for(auto role:{"REF B","REF V","REF C"}){
    const auto shortfall=ra::referencePeakShortfallDb(3.,pB,-5.,0.);
    row(std::string(role)+" raw",label,48000,raw,shortfall,"actual shared reference headroom");
    row(std::string(role)+" state",label,48000,raw>0.05,ra::displayedMatchIsLimited(true,shortfall,0.),"actual shared reference state");
    row(std::string(role)+" amount",label,48000,3.-raw,3.-shortfall,"actual calculated gain");
    row(std::string(role)+" lower A offer",label,48000,raw>0.5,shortfall>ra::peakShortfallToleranceDb,"actual documented threshold");
   }
   lc::MatchResult m;m.failure=lc::MatchFailure::none;m.measuredDb=3.;m.prePeakDbtp=pB;m.postPeakDbtp=-5.;m.ceilingDbtp=-1.;
   auto lp=lc::planMatch(m,0.);
   row("LISTEN raw",label,48000,raw,lp.neededPreGainDb-lp.preGainDb,"actual plan raw");
   row("LISTEN state",label,48000,raw>1e-9,lp.needsApproval,"actual preserve choice");
   row("LISTEN amount",label,48000,3.-raw,lp.preGainDb,"actual clamped candidate");
   row("LISTEN prompt",label,48000,raw>1e-9,lp.needsApproval,"actual choice flag, not gain authorization");
 }
 std::cerr<<checked<<" component rows; "<<fail<<" outside\n";return fail?1:0;
}
