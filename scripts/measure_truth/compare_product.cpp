// Isolated fixed C++ product components, not a native DAW result.
#include "reference_audition/ReferenceTargetLoudnessWindow.h"
#include "reference_audition/ReferenceLiveWindowLoudness.cpp"
#include "HyphaVuNeedleMotion.h"
#include "HyphaVuLiveTap.h"
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <regex>
#include <string>
#include <vector>
#include <cstring>
#include <optional>
#include <cmath>

using namespace hypha::reference_audition;
static std::optional<double> field(const std::string& json,const std::string& key)
{
    std::smatch m;
    if(!std::regex_search(json,m,std::regex("\""+key+"\":\\s*(null|[-+0-9.eE]+)")) || m[1]=="null") return {};
    return std::stod(m[1].str());
}
static std::vector<float> samples(const std::string& path)
{
    std::ifstream f(path,std::ios::binary);
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(f)), {});
    if(bytes.size()%4!=0)throw std::runtime_error("incomplete PCM");
    std::vector<float> pcm;
    pcm.reserve(bytes.size()/4);
    for(size_t i=0;i<bytes.size();i+=4){
        uint32_t bits=uint32_t(bytes[i])|(uint32_t(bytes[i+1])<<8)|(uint32_t(bytes[i+2])<<16)|(uint32_t(bytes[i+3])<<24);
        float v;std::memcpy(&v,&bits,4);pcm.push_back(v);
    }
    return pcm;
}
static int inspect(const std::string& base)
{
    std::ifstream f(base+".json");
    std::string json((std::istreambuf_iterator<char>(f)),{});
    auto rate=static_cast<int>(field(json,"rate").value());
    auto block=static_cast<int>(field(json,"block").value());
    auto pcm=samples(base+".f32");
    if(pcm.size()!=static_cast<size_t>(field(json,"frames").value())*2)return 2;
    int failures=0;
    auto report=[&](const char* metric,double actual,std::optional<double> want,double low,double high,const char* scope){
        bool pass=want ? std::isfinite(actual)&&actual-*want>=low&&actual-*want<=high : !std::isfinite(actual);
        std::cout<<metric<<'\t'<<base<<'\t'<<rate<<'\t'<<block<<'\t';
        if(want)std::cout<<*want;else std::cout<<"null";
        std::cout<<'\t';if(std::isfinite(actual))std::cout<<actual;else std::cout<<"null";
        std::cout<<'\t'<<low<<":"<<high<<'\t'<<(pass?"PASS":"FAIL")<<'\t'<<scope<<"\n";
        failures+=!pass;
    };
    const size_t frames=pcm.size()/2;
    KWeighting k;k.configure(rate);
    KWeighting::State st[2]{};
    std::vector<double> energy(frames);
    for(size_t at=0;at<frames;){
        auto end=std::min(frames,at+static_cast<size_t>(block));
        for(size_t i=at;i<end;++i)for(int c=0;c<2;++c){
            auto v=k.filter(pcm[i*2+c],st[c]);energy[i]+=v*v;
        }
        at=end;
    }
    auto window=[&](size_t n){
        if(frames<n)return NAN;
        double x=0;for(size_t i=frames-n;i<frames;++i)x+=energy[i];
        return x>0?static_cast<float>(-.691+10*std::log10(x/n)):NAN;
    };
    if(frames>=static_cast<size_t>(rate*4/10))
        report("lufs_m",window(rate*4/10),field(json,"lufs_m"),-.1,.1,"product KWeighting filter with independent power window");
    if(frames>=static_cast<size_t>(rate*3))
        report("lufs_s",window(rate*3),field(json,"lufs_s"),-.1,.1,"product KWeighting filter with independent power window");
    if(frames>=static_cast<size_t>(rate*4/10)&&frames%(rate/10)==0){
        TargetLoudnessWindow t;for(size_t i=0;i<frames;i+=rate/10)t.push(pcm.data()+i*2,rate,2);
        report("lufs_i_reference",t.window(static_cast<int>(frames/(rate/10))).lufs,field(json,"lufs_i"),-.1,.1,
               "actual reference MATCH gated window (not main Rust meter)");
    }
    if(json.find("\"vu_live_left\"")!=std::string::npos)
    {
        hypha::hybrid_vu::LiveTap tap;
        tap.prepare(rate,block);tap.setEnabled(true);
        for(size_t at=0;at<frames;){
            auto n=std::min(frames-at,static_cast<size_t>(block));
            tap.push(pcm.data()+at*2,static_cast<int>(n),2);
            at+=n;
        }
        report("vu_live_left",tap.level(0),field(json,"vu_live_left"),-.1,.1,"actual audio tap vs derived moving coil");
        report("vu_live_right",tap.level(1),field(json,"vu_live_right"),-.1,.1,"actual audio tap vs derived moving coil");
    }
    return failures?1:0;
}
static int needle(int rate,int block)
{
    using namespace hypha::hybrid_vu;
    NeedleState state;double maximum=0,first99=NAN;
    auto step=NeedleStep::forSeconds(1.0/rate);
    for(int at=0;at<rate;){
        int end=std::min(rate,at+block);
        while(at<end){step.apply(state,1.0);++at;maximum=std::max(maximum,state.value);
            if(!std::isfinite(first99)&&state.value>=.99)first99=1000.0*at/rate;}
    }
    const auto over=100*(maximum-1);
    bool passed=first99>=270&&first99<=330&&over>=1&&over<=1.5;
    std::cout<<"vu_rise_ms\tunit_step\t"<<rate<<'\t'<<block<<"\t300\t"<<first99<<"\t-30:30\t"<<(passed?"PASS":"FAIL")<<"\tactual NeedleStep\n";
    std::cout<<"vu_overshoot_pct\tunit_step\t"<<rate<<'\t'<<block<<"\t1.25\t"<<over<<"\t1:1.5 absolute\t"<<(passed?"PASS":"FAIL")<<"\tactual NeedleStep\n";
    return passed?0:1;
}
int main(int argc,char** argv)
{
    std::cout<<std::setprecision(12);
    if(argc==4&&std::string(argv[1])=="--needle")return needle(std::stoi(argv[2]),std::stoi(argv[3]));
    if(argc==2)return inspect(argv[1]);
    return 2;
}
