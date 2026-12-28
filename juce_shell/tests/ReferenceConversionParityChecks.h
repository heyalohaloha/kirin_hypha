#pragma once
#include "ReferenceScalarConversionOracle.h" // historical same-rate oracle only
#include "../src/reference_audition/ReferenceVisualAudio.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <iostream>

// Independently evaluate a long cosine-windowed sinc on a steady, band-limited
// synthetic tone. Do not reuse product coefficients, phase cache or source reads.
inline double referenceIndependentTone(int sourceRate,int hostRate,double frequency,
                                      std::int64_t output)
{
    constexpr int half=2048;
    constexpr long double pi=3.14159265358979323846264338327950288L;
    const long double x=static_cast<long double>(output)*sourceRate/hostRate;
    const auto center=static_cast<std::int64_t>(std::floor(x));
    const long double cutoff=std::min(1.L,static_cast<long double>(hostRate)/sourceRate);
    long double value=0,sum=0;
    for(int tap=-half+1;tap<=half;++tap){
        const auto p=center+tap;
        const long double d=x-p,z=pi*cutoff*d;
        const auto k=std::abs(z)<1e-18L?cutoff:cutoff*std::sin(z)/z;
        const auto w=k*std::pow(std::cos(pi*d/(2*half)),8);
        sum+=w;
        value+=w*(0.5f*static_cast<float>(std::sin(double(2*pi*frequency*p/sourceRate))));
    }
    return static_cast<double>(value/sum);
}

template <typename Reader, typename SineReader, typename Require>
void verifyReferenceConversionParity (Require&& require)
{
    constexpr std::array<std::pair<int,int>,7> rates{{
        {44100,48000},{48000,44100},{96000,48000},{48000,96000},
        {8000,48000},{192000,44100},{48000,48000}
    }};
    int cases=0;
    for(const auto [sourceRate,hostRate]:rates)for(int channels:{1,2})for(int frames:{128,517}){
        const auto length=10000;
        const auto hostEnd=(static_cast<std::int64_t>(length)*hostRate+sourceRate-1)/sourceRate;
        for(const auto start:{std::int64_t{0},std::int64_t{1777},hostEnd-12}){
            Reader original(sourceRate,channels,length),product(sourceRate,channels,length);
            juce::AudioBuffer<float>a,b,scratchA,scratchB;
            if(sourceRate==hostRate){
                require(hypha::reference_scalar_oracle::readReferenceVisualAudio(original,start,frames,hostRate,channels,a,scratchA,{}),
                        "same rate original succeeds");
                require(hypha::reference_audition::readReferenceVisualAudio(product,start,frames,hostRate,channels,b,scratchB),
                        "same rate product succeeds");
                // Preserve bit identity over decoded source frames. The product now explicitly
                // guarantees positive-zero padding beyond the decoded end (the frozen oracle
                // intentionally retains the previous reader contract).
                const int valid = static_cast<int>(std::clamp<std::int64_t>(original.lengthInSamples - start, 0, frames));
                const float zero = 0.0f;
                for(int c=0;c<channels;++c){
                    require(std::memcmp(a.getReadPointer(c),b.getReadPointer(c),sizeof(float)*valid)==0,
                            "same-rate decoded source bit identity retained");
                    for(int f=valid; f<frames; ++f)
                        require(std::memcmp(b.getReadPointer(c)+f,&zero,sizeof(float))==0,
                                "same-rate padding beyond decoded end is exact zero");
                }
            }else{
                require(hypha::reference_audition::readReferenceVisualAudio(product,start,frames,hostRate,channels,a,scratchA),
                        "converted page succeeds");
                const auto split=frames/2;
                require(hypha::reference_audition::readReferenceVisualAudio(original,start,split,hostRate,channels,b,scratchB),
                        "converted first segment succeeds");
                for(int c=0;c<channels;++c)require(std::memcmp(a.getReadPointer(c),b.getReadPointer(c),sizeof(float)*split)==0,
                        "page split bit identity first piece");
                require(hypha::reference_audition::readReferenceVisualAudio(original,start+split,frames-split,hostRate,channels,b,scratchB),
                        "converted second segment succeeds");
                for(int c=0;c<channels;++c)require(std::memcmp(a.getReadPointer(c)+split,b.getReadPointer(c),sizeof(float)*(frames-split))==0,
                        "page split bit identity second piece");
                Reader mono(sourceRate,1,length);
                require(hypha::reference_audition::readReferenceVisualAudio(mono,start,frames,hostRate,2,b,scratchB),
                        "mono stereo expansion succeeds");
                require(std::memcmp(b.getReadPointer(0),b.getReadPointer(1),sizeof(float)*frames)==0,
                        "mono L/R exact bit identity");
            }
            ++cases;
        }
        if(sourceRate!=hostRate){
            SineReader tone(sourceRate,1000,0.5f,channels,sourceRate*3);
            juce::AudioBuffer<float>out,scratch;
            require(hypha::reference_audition::readReferenceVisualAudio(tone,hostRate+123,17,hostRate,channels,out,scratch),
                    "steady independent tone source");
            for(int i=0;i<17;++i)for(int c=0;c<channels;++c)
                require(std::abs(out.getSample(c,i)-referenceIndependentTone(sourceRate,hostRate,1000,hostRate+123+i))<1e-6,
                        "long sinc independent difference below -120 dBFS");
        }
    }
    Reader reader(48000,2,10000);
    juce::AudioBuffer<float>output,scratch;
    require(!hypha::reference_audition::readReferenceVisualAudio(reader,-1,128,44100,2,output,scratch),"negative start invalid");
    require(!hypha::reference_audition::readReferenceVisualAudio(reader,0,128,44100,1,output,scratch),"wrong layout invalid");
    bool entered=false;
    require(!hypha::reference_audition::readReferenceVisualAudio(reader,0,128,44100,2,output,scratch,
        [&entered](const std::function<void()>&){entered=true;return false;}),"cancelled conversion not success");
    require(entered,"conversion guard still owns work");
    std::cout<<"Reference same-rate bits, converted page splits and independent long sinc: "<<cases<<" cases\n";
}
