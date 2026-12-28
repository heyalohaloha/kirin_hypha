#pragma once
// Isolated numeric fixture, used only by H763 standalone test via -I. Not JUCE, no device/UI.
#include <vector>
namespace juce{
struct String{ bool isNotEmpty()const{return false;} };
template<class T> class AudioBuffer{
 std::vector<std::vector<T>> pcm;
public:
 AudioBuffer(int c,int n):pcm(c,std::vector<T>(n)){}
 int getNumChannels()const{return (int)pcm.size();}
 int getNumSamples()const{return pcm.empty()?0:(int)pcm[0].size();}
 T* getWritePointer(int c){return pcm[c].data();}
 T getSample(int c,int n)const{return pcm[c][n];}
};
}
