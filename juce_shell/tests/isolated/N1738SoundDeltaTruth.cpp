#include "../../src/HyphaMeasureLive.h"
#include <iostream>
#include <limits>
#include <string_view>
int main(){
 using namespace hypha::measure_face;
 KirinObservatoryFrame f{};f.version=KIRIN_OBSERVATORY_FRAME_VERSION;f.signal_state=KIRIN_SIGNAL_STATE_ACTIVE;
 f.meter.state=KIRIN_METER_SESSION_ACTIVE;f.meter.channels=2;f.meter.observed_frames=48000;f.meter.lufs_m=-12;
 KirinMeasureSoundView sound{};sound.count=1;
 int count=0,pass=0;auto check=[&](bool b){++count;pass+=b;};
 auto read=[&](){return live(&f,false,KIRIN_PAIR_STATUS_PAIRED,KIRIN_MEASURE_SOUND_READY,sound,true);};
 for(unsigned rate:{44100,48000,88200,96000,176400,192000}){
  f.meter.observed_frames=rate;
  for(double pre:{-23.,-21.701,-9.991}) for(double gain:{-6.,-.1,0.,.1,6.}){
   const double post=pre+gain;const double exact=post-pre;
   sound.points[0]={0.,pre,post,exact};
   check(read().paired);
   sound.points[0].delta_lu=exact+.125;
   const auto falseReading=read();
   check(!falseReading.paired && falseReading.local && std::string_view(falseReading.hint).find("Incomplete paired reading")==0);
   sound.points[0].delta_lu=std::numeric_limits<double>::quiet_NaN();
   check(!read().paired);
   sound.points[0].delta_lu=exact;
   f.meter.channels=1;check(!read().paired);f.meter.channels=2;
  }
 }
 std::cout<<pass<<"/"<<count<<" SOUND display consistency checks\n";return count==pass?0:1;
}
