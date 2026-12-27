#pragma once
#include <vector>
#include <algorithm>
#include <cstdint>
#include <string>
#include <cstddef>
namespace juce {
using String=std::string;
class MemoryBlock { std::vector<std::uint8_t> bytes; public:MemoryBlock(std::size_t n,bool):bytes(n){} void* getData(){return bytes.data();} };
template<typename T> T jmax(T a,T b){return std::max(a,b);}
template<typename T> T jmin(T a,T b){return std::min(a,b);}
template<typename T> struct MathConstants { static constexpr T pi=3.1415926535897932384626433832795;static constexpr T twoPi=2*pi; };
template<typename T> class AudioBuffer {
 std::vector<std::vector<T>> pcm;
public:
 AudioBuffer()=default; AudioBuffer(int c,int f){setSize(c,f);}
 void setSize(int channels,int frames,bool=false,bool=false,bool=false){pcm.resize(channels);for(auto& c:pcm)c.resize(frames);}
 void clear(){for(auto& c:pcm)std::fill(c.begin(),c.end(),T{});}
 T getSample(int ch,int f)const{return pcm.at(ch).at(f);}
 const T* getReadPointer(int ch)const{return pcm.at(ch).data();}
 void setSample(int ch,int f,T value){pcm.at(ch).at(f)=value;}
 int getNumChannels()const{return int(pcm.size());}
 int getNumSamples()const{return pcm.empty()?0:int(pcm.front().size());}
};
class AudioFormatReader {
public:
 double sampleRate=0; unsigned numChannels=0;std::int64_t lengthInSamples=0;
 virtual ~AudioFormatReader()=default;
 virtual bool read(AudioBuffer<float>* out,int start,int n,std::int64_t pos,bool,bool)=0;
};
}
