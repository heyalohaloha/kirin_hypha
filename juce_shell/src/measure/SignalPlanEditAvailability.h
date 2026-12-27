#pragma once
#include <array>
#include <cmath>
#include <cstdint>
namespace hypha::measure_plan_edit {
inline constexpr std::array<double,10> frequencies {20,50,100,200,500,1000,2000,5000,10000,20000};
inline bool allowsHz(bool sine,bool level,bool levelFreq,std::uint32_t rate,std::uint64_t frames,double hz) noexcept
{
    if (!sine || !std::isfinite(hz) || hz<=0. || rate==0) return false;
    if (level) return hz<=rate*0.45;
    if (!levelFreq || hz>=rate*0.45) return false;
    const auto cycles=hz*double(frames)/double(rate);
    return cycles>=1. && std::abs(cycles-std::round(cycles))<=1e-9;
}
inline int frequencyChoices(bool sine,bool level,bool levelFreq,std::uint32_t rate,std::uint64_t frames) noexcept
{
    int n=0; for (auto hz:frequencies) if (allowsHz(sine,level,levelFreq,rate,frames,hz)) ++n;
    return n;
}
inline constexpr int waveChoices(bool level,bool levelFreq) noexcept { return level ? 2 : levelFreq ? 1 : 0; }
inline constexpr bool editOffered(bool locked,int choices) noexcept { return !locked && choices>=2; }
}
