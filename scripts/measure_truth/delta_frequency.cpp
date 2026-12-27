#include "HyphaSpectrumDeltaSelection.h"
#include "HyphaSpacePresentationGuard.h"
#include <cmath>
#include <iostream>
#include <limits>
namespace sp=hypha::spectrum_presentation;
namespace sd=hypha::spectrum_delta;
int main(){
 int n=0,bad=0;
 std::cout<<"metric\tfixture\trate\tblock\texpected\tproduct\ttolerance\tstatus\tscope\n";
 auto row=[&](const char* metric,int rate,int delay,double expected,double actual,double tol,const char* scope){
  const bool pass=std::isfinite(actual)&&std::abs(expected-actual)<=tol;++n;bad+=!pass;
  std::cout<<metric<<"\tdelay"<<delay<<'\t'<<rate<<"\t-\t"<<expected<<'\t'<<actual<<'\t'<<tol<<'\t'<<(pass?"PASS":"OUT")<<'\t'<<scope<<'\n';
 };
 for(int rate:{44100,48000,96000,192000})for(int delay:{0,1,63,4096,48000}){
  // The raw spectrum was independently checked for constant physical gain.
  // This is the actual UI consumer on an already-authorized synthetic receipt.
  KirinSpectrumView v{};v.has_data=v.post_has_data=1;v.status=KIRIN_SPECTRUM_ACTIVE;v.sample_rate=rate;
  v.shape_has_energy=1;v.shape_energy_delta_db=-3.7f;
  for(unsigned b=0;b<KIRIN_SPECTRUM_BAND_COUNT;++b){
   v.pre_dbfs[b]=-40.f;v.post_dbfs[b]=-43.7f;v.display_db[b]=-3.7f;v.shape_db[b]=0.f;v.shape_valid[b]=1;
  }
  const auto weights=sp::lowFrequencyCalmWeights<KIRIN_SPECTRUM_BAND_COUNT>(10.f,22000.f);
  const auto full=sd::select(v,false,weights),shape=sd::select(v,true,weights);
  for(unsigned band:{0u,32u,64u,128u,192u,255u}){
   row("FREQ full",rate,delay,-3.7,full.values[band],.001,"actual UI select; synthetic qualified product receipt");
   row("FREQ shape",rate,delay,0.,shape.values[band],.001,"actual UI select pure gain has no shape delta");
  }
  for(auto status:{KIRIN_SPECTRUM_NO_PAIR,KIRIN_SPECTRUM_WARMING_UP,KIRIN_SPECTRUM_UNAVAILABLE}){
   v.status=status;row("FREQ missing pair",rate,delay,0.,sd::select(v,false,weights).anyValid,0.,"actual UI selection clears stale numeric");
  }
  v.status=KIRIN_SPECTRUM_ACTIVE;v.shape_valid[7]=0;v.shape_db[7]=std::numeric_limits<float>::quiet_NaN();
  row("FREQ missing band",rate,delay,0.,sd::select(v,true,weights).valid[7],0.,"actual shape missing remains missing");
  for(double smooth:{0.,500.})for(double sign:{-1.,1.}){
   std::array<float,2> y{0,0},x{static_cast<float>(3.7*sign),static_cast<float>(3.7*sign)};
   for(int tick=1;tick<=10;++tick){sp::advanceSignedDeltaCurve(y,x,100,smooth);
    const double time=smooth>0?smooth:150.; // time constant from product disclosure
    const double expected=3.7*sign*(1-std::exp(-100.*tick/time));
    row("FREQ follow",rate,delay,expected,y[0],.01,"actual signed display smoothing, not sample truth");
   }
  }
  row("SPACE stereo only",rate,delay,0,hypha::space_guard::showStereoMetrics(1,true),0.,"actual mono guard no fake correlation");
  row("SPACE no data",rate,delay,0,hypha::space_guard::showStereoMetrics(2,false),0.,"actual missing stereo metrics guard");
 }
 std::cerr<<n<<" rows "<<bad<<" outside\n";return bad?1:0;
}
