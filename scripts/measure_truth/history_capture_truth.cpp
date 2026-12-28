#include "HyphaCaptureHistoryAnalysis.cpp"
#include <iostream>
#include <iomanip>
using namespace hypha::capture_history;
int main(){
 int pass=0,fail=0;
 auto row=[&](const std::string& key,double expected,double actual){
 bool ok=std::isfinite(actual)&&std::abs(expected-actual)<1e-10;
 (ok?pass:fail)++;std::cout<<key<<'\t'<<std::setprecision(14)<<expected<<'\t'<<actual<<'\t'<<(ok?"PASS":"FAIL")<<'\n';};
 for(auto rate:{44100,48000,88200,96000,176400,192000}){
 for(auto mode:{0,1,2,3,4,5,6,7}){
  const auto step=uint64_t(rate/10);
  std::vector<KirinMeterHistoryEntry> h(7);
  double vals[]={-8,-2,-7,-9,-.9,-.8,-6};
  for(size_t i=0;i<h.size();i++){
   h[i].generation=4;h[i].run_id=1;h[i].measurement_epoch=1;
   h[i].first_observed_frames=h[i].last_observed_frames=(i+1)*step;
   h[i].observation_count=1;h[i].resolution=KIRIN_METER_HISTORY_10_HZ;
   h[i].true_peak={-20,vals[i],-20};
  }
  if(mode==1)for(size_t i=5;i<h.size();i++){h[i].first_observed_frames+=step;h[i].last_observed_frames+=step;}
  if(mode==2)h[4].true_peak.max=std::numeric_limits<double>::quiet_NaN();
  if(mode==3)h[4].true_peak.max=-std::numeric_limits<double>::infinity();
  if(mode==4)h[5].measurement_epoch=2;
  if(mode==5)h[5].run_id=2;
  if(mode==6)for(auto& e:h)e.true_peak.max=std::numeric_limits<double>::quiet_NaN();
  if(mode==7)for(auto& e:h)e.true_peak.max=-1;
  auto s=analyseTruePeak(h,rate);auto key=std::to_string(rate)+"/"+std::to_string(mode);
  row(key+"/available",mode!=6,s.available);
  row(key+"/events",mode==6||mode==7?0:mode==1||mode==4||mode==5?2:1,s.eventIndices.size());
  if(mode!=6){
   row(key+"/max",mode==7?-1:-.8,s.windowMaximumDbtp);
   row(key+"/index",mode==7?0:5,s.windowMaximumIndex);
   row(key+"/age",mode==7?.6:.1,s.secondsBeforeEnd);
  }
  auto frozen=h;retainThrough(frozen,h[4].last_observed_frames);
  row(key+"/freeze-count",5,frozen.size());
  retainThrough(frozen,0);row(key+"/no-observation",0,frozen.size());
 }
 }
 std::cerr<<"pass="<<pass<<" fail="<<fail<<'\n';return fail?1:0;
}
#ifdef HN_STANDALONE_GEOMETRY
namespace juce {
Colour::Colour(uint32 col) noexcept : argb(static_cast<uint8>((col>>24)&255),static_cast<uint8>((col>>16)&255),static_cast<uint8>((col>>8)&255),static_cast<uint8>(col&255)) {}
Colour Colour::interpolatedWith(Colour, float) const noexcept { return *this; }
Colour Colour::brighter(float) const noexcept { return *this; }
void logAssertion(const char*, int) noexcept { std::abort(); }
bool juce_isRunningUnderDebugger() noexcept { return false; }
}
#endif
