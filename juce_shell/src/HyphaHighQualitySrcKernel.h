#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <vector>

namespace hypha::high_quality_src
{
constexpr double pi = 3.1415926535897932384626433832795;
inline int halfTaps (double ratio, int lowerRateHalf=64) noexcept
{ return static_cast<int> (std::ceil (double(lowerRateHalf) * std::max (1.0, ratio))); }
inline double bessel0(double x) noexcept {
    const double a=x*x*0.25;
    double value=1.0,term=1.0;
    for(int k=1;k<=28;++k){term*=a/(double(k)*k);value+=term;}
    return value;
}
inline void weights(double phase,double ratio,int half,double* output) noexcept
{
    constexpr double beta=12.6;
    const double denominator=bessel0(beta);
    const double cutoff=std::min(1.0,1.0/ratio);
    double sum=0.0;
    for(int tap=-half+1;tap<=half;++tap){
        const double distance=phase-double(tap);
        const double scaled=pi*cutoff*distance;
        const double sinc=std::abs(scaled)<1e-12?cutoff:cutoff*std::sin(scaled)/scaled;
        const double x=distance/half;
        const double window=std::abs(x)>=1.0?0.0:bessel0(beta*std::sqrt(1.0-x*x))/denominator;
        const auto index=static_cast<std::size_t>(tap+half-1);
        output[index]=sinc*window;
        sum+=output[index];
    }
    if(sum!=0.0)for(int t=0;t<2*half;++t)output[t]/=sum;
}
// Half-open interval boundaries use ceil; -1 is invalid.
inline std::int64_t outputSample(std::int64_t source,std::int64_t from,std::int64_t to) noexcept {
    if(source<0||from<8000||from>768000||to<8000||to>768000)return -1;
    const auto whole=source/from,remainder=source%from;
    const auto fraction=(remainder*to+from-1)/from;
    if(whole>(std::numeric_limits<std::int64_t>::max()-fraction)/to)return -1;
    return whole*to+fraction;
}
inline std::int64_t nearestOutputSample(std::int64_t source,std::int64_t from,std::int64_t to) noexcept {
    if(source<0||from<8000||from>768000||to<8000||to>768000)return -1;
    const auto whole=source/from,remainder=source%from;
    const auto fraction=(remainder*to+from/2)/from;
    if(whole>(std::numeric_limits<std::int64_t>::max()-fraction)/to)return -1;
    return whole*to+fraction;
}
// Owned by one non-audio decoder/worker. No static/thread lifetime.
struct PhaseTable {
    static constexpr std::size_t maximumBytes=8*1024*1024;
    std::uint64_t denominator=0, divisor=1;
    int half=0;
    double ratio=1,preparedSource=0;
    int preparedTarget=0;
    std::uint64_t builds=0,computedRows=0;
    std::vector<double> table, keys;
    void prepare(double source,int target,int taps) {
        if(preparedSource==source&&preparedTarget==target&&half==taps)return;
        ++builds;
        preparedSource=source; preparedTarget=target;
        ratio=source/target; half=taps;
        std::vector<double>().swap(table); std::vector<double>().swap(keys); denominator=0; divisor=1;
        const auto rate=static_cast<std::uint64_t>(source);
        if(double(rate)==source){
            divisor=std::gcd(rate,std::uint64_t(target)); denominator=target/divisor;
            const auto count=denominator*std::uint64_t(2*half);
            if(count<=maximumBytes/sizeof(double)){
                table.resize(static_cast<std::size_t>(count));
                for(std::uint64_t p=0;p<denominator;++p){
                    weights(double(p)/denominator,ratio,half,table.data()+p*2*half); ++computedRows;
                }
                return;
            }
            denominator=0;
        }
        // An exact bounded cache, no quantization of the phase. One page can
        // reuse a coefficient row and successive pages retain their owner.
        const auto slots=maximumBytes/(sizeof(double)*static_cast<std::size_t>(2*half+1));
        table.resize(slots*2*half); keys.assign(slots,-1.0);
    }
    const double* at(std::uint64_t remainder,double fraction,double* fallback) noexcept {
        if(denominator!=0&&!table.empty())return table.data()+(remainder/divisor)*2*half;
        if(keys.empty()){weights(fraction,ratio,half,fallback);++computedRows;return fallback;}
        const auto slot=std::min(keys.size()-1,static_cast<std::size_t>(fraction*double(keys.size())));
        auto* row=table.data()+slot*2*half;
        if(keys[slot]!=fraction){weights(fraction,ratio,half,row);keys[slot]=fraction;++computedRows;}
        return row;
    }
};
// Fixed four-lane accumulation. Explicit fused rounding and fixed reduction
// order remove optimizer-dependent contraction; zero-padded edges stay zero.
inline double accumulate(const float* input,std::int64_t count,std::int64_t start,const double* w,int taps) noexcept {
    if(count<=0||start>=count||start<=-std::int64_t(taps))return 0.0;
    const int first=static_cast<int>(std::max<std::int64_t>(0,-start));
    const int last=static_cast<int>(std::min<std::int64_t>(taps,count-start));
    double sums[4]{};
    for(int t=first;t<last;++t) sums[t&3]=std::fma(double(input[start+t]),w[t],sums[t&3]);
    return (sums[0]+sums[1])+(sums[2]+sums[3]);
}

}
