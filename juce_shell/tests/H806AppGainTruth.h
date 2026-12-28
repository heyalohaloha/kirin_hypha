// Self-generated PCM; real capture-wire ingress, measurement, match plan and RefOutput render.
// No physical DAW, OS mixer or device. This is a native candidate to run on the QA build.
#include "../src/app_compare/AppCompareRefMeasurement.h"
#include <vector>
static bool h806AppGainTruth()
{
    using namespace hypha::app_compare;
    namespace wire = kirin::app_compare::wire;
    constexpr unsigned chunk = 1024;
    constexpr std::uint64_t epoch = 806;
    for (unsigned rate : {44100u,48000u})
      for (int shape=0; shape<3; ++shape)
        for (double requested : {-12.,-6.,-1.1,0.,3.,9.})
          for (bool cappedCase : {false,true})
        {
            if (cappedCase && (shape != 0 || requested != 9.)) continue;
            const unsigned samples = rate*10;
            std::vector<float> input(samples), reference(samples);
            std::uint32_t seed = 12345, index = 0;
            std::array<double,12> pink {};
            const auto random = [&] {
                seed = seed*1664525u + 1013904223u;
                return (double(seed)/4294967296.0)*2.0-1.0;
            };
            for (unsigned n=0;n<samples;++n)
            {
                ++index;
                for (unsigned k=0;k<pink.size();++k)
                    if ((index & ((1u << k)-1u))==0u) pink[k]=random();
                double sum=0.; for(auto v:pink) sum+=v;
                const auto tone=std::sin(2.*std::acos(-1.)*1000.*double(n)/rate);
                const auto amp=cappedCase ? .86 : shape==2 && n>=samples/2 ? .06 : .025;
                input[n]=static_cast<float>(shape==1 ? .025*sum/double(pink.size()) : amp*tone);
                reference[n]=static_cast<float>(input[n]*std::pow(10.,requested/20.));
            }
            RefMeasurement e,a; e.reset(epoch);a.reset(epoch);
            for(unsigned from=0;from<samples;from+=chunk)
            {
                const int n=static_cast<int>(std::min(chunk,samples-from));
                if(!e.push(input.data()+from,n,rate,1,epoch) ||
                   !a.push(reference.data()+from,n,rate,1,epoch)) return false;
            }
            const auto plan=planMatch(a.facts(),e.facts(),epoch);
            if(plan.status==MatchStatus::waiting || std::abs(plan.targetDb+plan.shortfallDb()-requested)>.05) return false;
            if(cappedCase != (plan.status==MatchStatus::insufficientHeadroom)) return false;
            mac::TapWireAdapter sender; sender.identity={11,12,epoch,1};
            sender.clockDomain=sender.tickNumerator=sender.tickDenominator=1;
            RefOutput route(true);
            if(!route.armQuiescent({sender.identity,rate,1,wire::Layout::stereoLR,100000000},epoch)) return false;
            route.publishMatch(plan);
            const auto display=route.initialMatchDisplay(epoch);
            if(!display.known || std::abs(display.baseGainDb-plan.targetDb)>.05) return false;
            std::array<std::uint8_t,mac::TapWireAdapter::maxPacketBytes> bytes {};
            float interleaved[chunk*2]{},left[chunk]{},right[chunk]{};
            float* out[]{left,right};
            const unsigned delay=2u*static_cast<unsigned>(std::llround(rate*.0025));
            double original=0.,actual=0.;
            for(unsigned from=0;from<samples;from+=chunk)
            {
                const unsigned n=std::min(chunk,samples-from);
                for(unsigned i=0;i<n;++i){interleaved[2*i]=interleaved[2*i+1]=input[from+i];left[i]=right[i]=0.f;}
                const auto time=static_cast<std::uint64_t>(from)*1000000000/rate+1000;
                const auto size=sender.encode({{rate,2},interleaved,n,time,epoch},bytes.data(),bytes.size());
                if(!from)
                {
                    if(!route.inputFirstApprovedProductFrame(epoch,bytes.data(),size,time+1))return false;
                    route.select(true);
                }
                else if(!route.input(bytes.data(),size,time+1))return false;
                if(!route.render(out,2,n,rate,time+2,{true,false,false,false,false,0},[]{}))return false;
                for(unsigned i=0;i<n;++i) if(from+i>=rate*8+delay)
                {
                    const auto x=input[from+i-delay];if(!std::isfinite(left[i])||!std::isfinite(right[i]))return false;
                    original+=double(x)*x;actual+=double(left[i])*left[i];
                }
            }
            if(original<=0.||actual<=0.||std::abs(10.*std::log10(actual/original)-display.baseGainDb)>.05)return false;
        }
    return true;
}
