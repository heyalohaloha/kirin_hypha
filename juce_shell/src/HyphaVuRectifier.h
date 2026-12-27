#pragma once
#include <array>
#include <vector>
#include <algorithm>
#include <cmath>
namespace hypha::hybrid_vu {
inline constexpr std::array<std::array<float,8>,3> vuCoefficients{{
{{-1.782188427937e-02f,5.579649207239e-02f,-1.521572481909e-01f,8.976560710076e-01f,2.833732180275e-01f,-9.146045776826e-02f,3.285685836868e-02f,-8.243049237675e-03f}},
{{-1.763897714949e-02f,6.104648738724e-02f,-1.660083331299e-01f,6.226008228922e-01f,6.226008228922e-01f,-1.660083331299e-01f,6.104648738724e-02f,-1.763897714949e-02f}},
{{-8.243049237675e-03f,3.285685836868e-02f,-9.146045776826e-02f,2.833732180275e-01f,8.976560710076e-01f,-1.521572481909e-01f,5.579649207239e-02f,-1.782188427937e-02f}}
}};
struct Rectifier {
    unsigned factor=1;
    std::array<float,8> history{};
    unsigned at=0;
    void prepare(double rate) noexcept{factor=rate<=48000?4:rate<=96000?2:1; reset();}
    void reset() noexcept{history.fill(0);at=0;}
    float push(float s)noexcept{
       if(factor==1)return std::abs(s);
       history[at]=s;at=(at+1)&7;
       float v=std::abs(history[(at+3)&7]);
       for(unsigned p=0;p<3;p++){
         if(factor==2&&p!=1)continue;
         const float centre=history[(at+3)&7];
         float y=0;for(unsigned j=0;j<8;j++)y+=(history[(at+j)&7]-centre)*vuCoefficients[p][j];
         y+=centre;
         v+=std::abs(y);
       }
       return v/float(factor);
    }
};
class RectifierBlock {
public:
 void prepare(double rate,int frames){factor=rate<=48000?4:rate<=96000?2:1;capacity=std::max(64,frames);for(auto&x:input)x.assign(size_t(capacity)+7,0.f);for(auto&x:output)x.assign(size_t(capacity),0.f);reset();}
 void reset()noexcept{for(auto&x:input)std::fill_n(x.begin(),std::min(size_t(7),x.size()),0.f);}
 int maxFrames()const noexcept{return capacity;}
 bool bypass()const noexcept{return factor==1;}
 void feed(const float* samples,int frames,int channels,int tapped)noexcept{
    for(int ch=0;ch<tapped;ch++){
       auto* in=input[ch].data();auto* out=output[ch].data();
       for(int i=0;i<frames;i++)in[i+7]=samples[i*channels+ch];
       const auto project=[](const float* __restrict in,const std::array<float,8>& c)noexcept{
            // Differences from the centre sample: a constant input comes out bit for bit (DC gain is exactly 1).
            const float m=in[3];
            return m+((((in[0]-m)*c[0]+(in[1]-m)*c[1])+((in[2]-m)*c[2]+(in[3]-m)*c[3]))
                  +(((in[4]-m)*c[4]+(in[5]-m)*c[5])+((in[6]-m)*c[6]+(in[7]-m)*c[7])));
       };
       if(factor==4){
           for(int i=0;i<frames;i++)out[i]=.25f*((std::abs(in[i+3])+std::abs(project(in+i,vuCoefficients[0])))+
                   (std::abs(project(in+i,vuCoefficients[1]))+std::abs(project(in+i,vuCoefficients[2]))));
       }else if(factor==2){
           for(int i=0;i<frames;i++)out[i]=.5f*(std::abs(in[i+3])+std::abs(project(in+i,vuCoefficients[1])));
       }else{for(int i=0;i<frames;i++)out[i]=std::abs(in[i+7]);}
       // Forward overlap with input[0..6] is safe (source starts at frames >=1).
       for(int i=0;i<7;i++)in[i]=in[frames+i];
    }
 }
 const float* chunk(int ch)const noexcept{return output[ch].data();}
private:
 unsigned factor=1;int capacity=64;std::array<std::vector<float>,2> input,output;
};
}
