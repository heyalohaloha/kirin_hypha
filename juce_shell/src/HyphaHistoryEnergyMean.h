#pragma once
#include <cmath>
#include <cstdint>
#include <limits>
namespace hypha::history_mean
{
struct WeightedEnergy {
    double scale{}, sum{};
    std::uint64_t count{};
    void add(double db,std::uint64_t n) noexcept {
        if(!std::isfinite(db)||!n)return;
        if(!count){scale=db;sum=static_cast<double>(n);}
        else if(db>scale){sum=sum*std::pow(10.,(scale-db)/10.)+static_cast<double>(n);scale=db;}
        else sum+=static_cast<double>(n)*std::pow(10.,(db-scale)/10.);
        count+=n;
    }
    double finish() const noexcept {
        return count? scale+10.*std::log10(sum/static_cast<double>(count)):
                     std::numeric_limits<double>::quiet_NaN();
    }
};
}
