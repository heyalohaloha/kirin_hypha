#include "HyphaTimeAxisContract.h"
#include <cmath>
#include <iostream>
#include <string>
using namespace hypha::time_history;
int main(int argc, char** argv) {
    unsigned pass=0, fail=0;
    auto row=[&](const std::string& key,double expected,double actual){
        bool ok=std::isfinite(actual)&&std::abs(expected-actual)<1e-11;
        std::cout<<key<<'\t'<<expected<<'\t'<<actual<<'\t'<<(ok?"PASS":"FAIL")<<'\n';
        ok?++pass:++fail;
    };
    if(argc>1 && std::string(argv[1])=="extreme") {
        std::vector<KirinMeterHistoryEntry> h(3);
        h[0].last_timeline_endpoint_samples=INT64_MIN+1;
        h[1].last_timeline_endpoint_samples=0;
        h[2].last_timeline_endpoint_samples=INT64_MAX;
        auto a=selectAxis(h);
        row("INT64-mid",0.5,normalizedX(a,h[1],1,3));
        row("INT64-end",1,normalizedX(a,h[2],2,3));
    } else {
        for(auto rate : {44100,48000,88200,96000,176400,192000}) {
            for(auto duration : {3,30,300,600,3600,28800}) {
                for(auto epochSplit : {false,true}) {
                    std::vector<KirinMeterHistoryEntry> h(5);
                    for(int i=0;i<5;++i) {
                        h[i].measurement_epoch=100+(epochSplit&&i>=2);
                        h[i].generation=4; h[i].run_id=9;
                        h[i].last_observed_frames=uint64_t(rate)*duration*i/4;
                        h[i].last_timeline_endpoint_samples=-int64_t(rate)+int64_t(rate)*duration*i*i/16;
                    }
                    auto a=selectAxis(h);
                    std::string key=std::to_string(rate)+"/"+std::to_string(duration)+"/"+std::to_string(epochSplit);
                    row(key+"/axis",double(epochSplit?AxisMode::sessionWithDawRuns:AxisMode::daw),double(a.mode));
                    for(int i=0;i<5;++i) row(key+"/x"+std::to_string(i),epochSplit?double(uint64_t(rate)*duration*i/4)/(rate*double(duration)):double(uint64_t(rate)*duration*i*i/16)/(rate*double(duration)),normalizedX(a,h[i],i,5));
                }
            }
        }
        std::vector<KirinMeterHistoryEntry> h(3);
        h[0].run_id=h[1].run_id=h[2].run_id=1;
        h[0].last_timeline_endpoint_samples=0;
        h[1].last_timeline_endpoint_samples=10;
        h[2].last_timeline_endpoint_samples=100;
        auto a=selectAxis(h);
        row("existing-time-axis",0.1,normalizedX(a,h[1],1,3));
        h[1].last_timeline_endpoint_samples=INT64_MIN;
        h[1].last_observed_frames=25; h[2].last_observed_frames=100;
        a=selectAxis(h);
        row("missing-daw-mode",double(AxisMode::session),double(a.mode));
        row("missing-daw-x",0.25,normalizedX(a,h[1],1,3));
    }
    std::cerr<<"pass="<<pass<<" fail="<<fail<<"\n";
    return fail?1:0;
}
