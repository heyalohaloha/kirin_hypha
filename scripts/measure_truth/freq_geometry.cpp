#include "HyphaSpectrumGeometry.h"
#include <iostream>
#include <iomanip>
#include <cmath>
using namespace hypha::spectrum_geometry;
int main(){int failures=0;std::cout<<"metric\tfixture\trate\tblock\texpected\tproduct\ttolerance\tstatus\tscope\n";
auto row=[&](const char* name,double want,double got,double tol){bool ok=std::isfinite(got)&&std::abs(got-want)<=tol;failures+=!ok;std::cout<<name<<"\tcoordinate\t-\t-\t"<<std::setprecision(12)<<want<<'\t'<<got<<'\t'<<tol<<'\t'<<(ok?"PASS":"OUT")<<"\tactual UI geometry helper; not native paint\n";};
for(float minimum:{10.f,20.f})for(float maximum:{300.f,22000.f})for(int i=0;i<256;++i){double t=(i+.5)/256.; row("center X",t,bandCentreNormalisedX(i),1e-6); row("center position",i,bandPositionForNormalisedX(float(t)),.0001); double f=minimum*std::pow(double(maximum)/minimum,t); row("freq X",t,normalisedXForFrequency(float(f),minimum,maximum),1e-6); row("freq invert",f,frequencyForProbeNormalisedX(float(t),minimum,maximum),std::max(.0001,f*2e-6));}
for(auto width:{355.f,576.f,1024.f})for(auto height:{129.f,280.f,576.f})for(float db:{-24.f,-12.f,0.f,12.f,24.f}){juce::Rectangle<float> p(0,10,width,height);double range=KIRIN_SPECTRUM_DISPLAY_RANGE_DB;double t=(range-std::clamp(double(db),-range,range))/(2*range);row("Y delta",10+t*height,yForDeltaDb(db,p),.0001);}
return failures?1:0;}
// Standalone link-only shims. Geometry uses no Colour value; assertions remain fail-fast.
// Native JUCE build must omit this macro and link its regular runtime instead.
#ifdef HN_STANDALONE_GEOMETRY
namespace juce {
Colour::Colour(uint32 col) noexcept : argb(static_cast<uint8>((col>>24)&255),static_cast<uint8>((col>>16)&255),static_cast<uint8>((col>>8)&255),static_cast<uint8>(col&255)) {}
void logAssertion(const char*, int) noexcept { std::abort(); }
bool juce_isRunningUnderDebugger() noexcept { return false; }
}
#endif
