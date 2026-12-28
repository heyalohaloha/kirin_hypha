#include "HyphaLiveDeltaFramePoll.h"
#include "HyphaW5LevelPresentation.h"
#include <cmath>
#include <iostream>
#include <limits>
using namespace hypha::observatory;
KirinObservatoryFrame playing(){
 KirinObservatoryFrame f{};f.version=KIRIN_OBSERVATORY_FRAME_VERSION;f.signal_state=KIRIN_SIGNAL_STATE_ACTIVE;
 f.meter.state=KIRIN_METER_SESSION_ACTIVE;f.meter.measurement_epoch=3;f.meter.generation=4;
 f.meter.sample_rate=48000;f.meter.channels=2;f.meter.layout_id=2;f.meter.channel_positions[0]=1;f.meter.channel_positions[1]=2;
 f.meter.active_frames=f.meter.observed_frames=192000;
 f.comparison_state=KIRIN_COMPARISON_STATE_ACTIVE;f.comparison_identity=9;f.comparison_generation=10;
 f.delta_available=1;f.delta.lufs=-3.7;f.delta.lufs_s=-3.7;f.delta.true_peak=-3.7;f.delta.crest=0;
 return f;
}
int main(){
 int n=0,fail=0;
 std::cout<<"metric\tfixture\trate\tblock\texpected\tproduct\ttolerance\tstatus\tscope\n";
 for(int state=0;state<13;++state){
  auto f=playing();
  bool keep=state==0||state==11;
  const bool success=pollLiveDeltaFrame(f,[&](auto& p){
   switch(state){
    case 0:p.meter.observed_frames+=4800;p.meter.active_frames+=4800;break;
    case 1:p.meter.sample_rate=96000;break;
    case 2:p.meter.channels=1;break;
    case 3:p.meter.layout_id=3;break;
    case 4:p.meter.channel_positions[1]=3;break;
    case 5:p.meter.measurement_epoch++;break;
    case 6:p.meter.generation++;break;
    case 7:p.meter.observed_frames=4800;break;
    case 8:p.meter.active_frames=4800;break;
    case 9:p.signal_state=KIRIN_SIGNAL_STATE_INACTIVE;break;
    case 10:p.meter_stalled=1;break;
    case 11:break;
    case 12:p.comparison_generation++;p.comparison_identity++;break;
   }
   return true;
  });
  const bool pass=success&&bool(f.delta_available)==keep&&(keep||std::isnan(f.delta.true_peak));
  ++n;fail+=!pass;
  std::cout<<"LEVEL busy\t"<<state<<"\t48000\t-\t"<<keep<<'\t'<<unsigned(f.delta_available)<<"\texact\t"<<(pass?"PASS":"OUT")<<"\tactual poll live; direct observed format/identity changes must clear old PRE\n";
 }
 for(int state=0;state<10;++state){
  auto f=playing();f.delta_available=0;
  KirinW5LevelDelta p{};p.measurement_epoch=f.meter.measurement_epoch;p.meter_generation=f.meter.generation;p.observed_frames=f.meter.observed_frames;
  p.remaining_ms=1000;p.mask=1;p.values[0]=-3.7;
  W5LevelPresentation w;w.set(f,&p,0);
  switch(state){case 1:f.comparison_generation++;break;case 2:f.comparison_identity++;break;case 3:f.meter.measurement_epoch++;break;case 4:f.meter.observed_frames++;break;case 6:f.meter.sample_rate=96000;break;case 7:f.meter.channels=1;break;case 8:f.meter.layout_id=3;break;case 9:f.meter.channel_positions[1]=3;break;default:break;}
  const bool expected=state==0;const auto* actual=w.current(f,state==5?1000:5);
  const bool pass=bool(actual)==expected;++n;fail+=!pass;
  std::cout<<"W5 freshness\t"<<state<<"\t48000\t-\t"<<expected<<'\t'<<bool(actual)<<"\texact\t"<<(pass?"PASS":"OUT")<<"\tactual W5 optional difference packet\n";
 }
 // A previously emitted W5 receipt cannot restart its TTL under a new
 // format even when the upstream control poll retries the identical packet.
 for(int type=0;type<3;++type){
  auto f=playing();f.delta_available=0;
  KirinW5LevelDelta p{};p.measurement_epoch=f.meter.measurement_epoch;p.meter_generation=f.meter.generation;p.observed_frames=f.meter.observed_frames;
  p.remaining_ms=1000;p.mask=1;p.values[0]=-3.7;p.post_ticket=1;p.binding_revision=1;
  W5LevelPresentation w;w.set(f,&p,0);
  f.meter.sample_rate=96000;
  if(type==1)p.post_ticket=2;
  if(type==2){p.post_ticket=3;p.values[0]=0.;}
  w.set(f,&p,2);
  const auto* after=w.current(f,3);const bool want=type!=0;
  const bool good=bool(after)==want&&(!after||after->values[0]==p.values[0]);
  ++n;fail+=!good;
  std::cout<<"W5 repoll\t"<<type<<"\t96000\t-\t"<<want<<'\t'<<bool(after)<<"\texact\t"<<(good?"PASS":"OUT")<<"\told receipt not reauthorized; new distinct W5 receipt may publish\n";
 }
 std::cerr<<n<<" rows "<<fail<<" outside\n";return fail?1:0;
}
