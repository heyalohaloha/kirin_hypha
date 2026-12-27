#include "HyphaHistoryEnergyMean.h"
#include <iostream>
#include <vector>
#include <optional>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <numeric>
int main(){
    using hypha::history_mean::WeightedEnergy;
    int errors=0,oldErrors=0,rows=0;
    std::cout << std::setprecision(14) << "rate\tinterval\tpattern\tvalid\told\tnew\ttruth\toldErr\tnewErr\tredecimationErr\n";
    for(int fs:{44100,48000,88200,96000,176400,192000})
    for(int n:{10,100,600,1024,3600})
    for(int shape=0;shape<20;shape++){
        std::vector<std::optional<double>> v;
        // Independently generated, equal 100ms observation weights. Null is missing,
        // finite -120 represents very quiet measured input, not a missing observation.
        for(int i=0;i<n;i++){
            double t=(double)i/n;
            std::optional<double> a=-20.;
            switch(shape%10){
                case 0:break;case 1:a=t<.5?-20.:-26.;break;
                case 2:a=-40.+30.*t;break;case 3:if(i%7<2)a.reset();else a=-20.-(i%5);break;
                case 4:a=i%3==0?-120.:-18.;break;
                case 5:a=t>.1&&t<.9?-60.:-12.;break;
                case 6:if(i%2==0)a.reset();else a=-44.+20*t;break;
                case 7:a=-25.+9*std::sin(t*6.283185307179586);break;
                case 8:a=-30.+(i%2?6.:-6.);break;
                case 9:a=i%11==0?std::nullopt:std::optional<double>(-1.-40*t);break;
            }
            if(shape>=10&&a)*a+=3.25+std::sin(t*3.14159265358979);
            v.push_back(a);
        }
        WeightedEnergy product;
        long double truthEnergy=0, arithmetic=0;unsigned count=0;
        for(auto a:v)if(a){truthEnergy+=std::pow(10.L,(long double)*a/10.L);arithmetic+=*a;count++;product.add(*a,1);}
        double expected=10.*std::log10(truthEnergy/count),old=arithmetic/count,actual=product.finish();
        // Ten rounds of pairwise bucket compaction, correct finite weights.
        std::vector<WeightedEnergy> buckets;
        for(auto a:v){WeightedEnergy p;if(a)p.add(*a,1);buckets.push_back(p);}
        for(int k=0;k<10;k++){std::vector<WeightedEnergy> next;
          for(size_t i=0;i<buckets.size();i+=2){WeightedEnergy p;const auto&a=buckets[i];if(a.count)p.add(a.finish(),a.count);
            if(i+1<buckets.size()){const auto&b=buckets[i+1];if(b.count)p.add(b.finish(),b.count);}next.push_back(p);}buckets=std::move(next);}
        WeightedEnergy last;for(const auto& a:buckets)if(a.count)last.add(a.finish(),a.count);
        const double err=std::abs(actual-expected),red=std::abs(last.finish()-expected);
        errors+=err>.05||red>.05;oldErrors+=std::abs(old-expected)>.05;rows++;
        std::cout<<fs<<'\t'<<n<<'\t'<<shape<<'\t'<<count<<'\t'<<old<<'\t'<<actual<<'\t'<<expected<<'\t'<<std::abs(old-expected)<<'\t'<<err<<'\t'<<red<<'\n';
    }
    std::cerr<<"rows="<<rows<<" old_fail="<<oldErrors<<" new_fail="<<errors<<"\n";
    return errors!=0;
}
