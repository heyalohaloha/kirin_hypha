#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>
namespace hypha::signal_product::export_proof
{
// Exact measured flag is admitted only without a contradictory reason.
// VARYING permits the measured input coordinate and a qualified ordered range,
// not a scalar output/difference. A missing row never carries a measurement.
inline std::uint32_t mask(std::uint32_t given,const std::array<double,5>& v,
                          double x,std::string_view reason) noexcept {
    if(!std::isfinite(x))return 0;
    auto bits=given&31u;
    for(unsigned i=0;i<5;++i)if(!std::isfinite(v[i]))bits&=~(1u<<i);
    if((given&32u)&&reason.empty()&&(bits&7u))return bits|32u;
    if(reason.find("VARYING")!=std::string_view::npos){
        unsigned out=(bits&1u)&&v[0]==x?1u:0u;
        if((bits&24u)==24u&&v[3]<=v[4])out|=24u;
        return out;
    }
    return 0;
}
}
