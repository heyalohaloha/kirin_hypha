// Numeric/date clipboard free estimate, with system UI fonts only (not JUCE).
#include "juce_shell/src/HyphaObservatoryContract.h"
#include <CoreFoundation/CoreFoundation.h>
#include <CoreText/CoreText.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
using namespace hypha::observatory;
static double width(const char* text,bool ja,double size){
    const auto language=ja?CFSTR("ja"):CFSTR("en");
    auto font=CTFontCreateUIFontForLanguage(kCTFontUIFontSystem,size,language);
    if(!font)std::abort();
    auto raw=CFStringCreateWithCString(nullptr,text,kCFStringEncodingUTF8);
    const void* k[]={kCTFontAttributeName};const void* v[]={font};
    auto attributes=CFDictionaryCreate(nullptr,k,v,1,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
    auto expression=CFAttributedStringCreate(nullptr,raw,attributes);
    auto line=CTLineCreateWithAttributedString(expression);
    const auto w=CTLineGetTypographicBounds(line,nullptr,nullptr,nullptr);
    CFRelease(line);CFRelease(expression);CFRelease(attributes);CFRelease(raw);CFRelease(font);
    return w;
}
struct D { int w, more, gap; };
static D rail(int w){
    if(w>=740)return{326,66,10};
    if(w>=500)return{256,52,8};
    if(w>=390)return{182,46,6};
    if(w>=335)return{155,38,5};
    return{124,34,4};
}
static int budget(int area,bool ja){
    const auto d=rail(area);
    const int opts=std::max(d.more,area>=500?(ja?128:108):(ja?96:52));
    const int w=std::clamp((area-opts-2*d.gap)/2,0,d.w);
    const int row=std::min(area-6,2*(w+d.gap)+opts)-(area>=520?20:4);
    return row-(area>=720?40:area>=520?32:20)-12;
}
static double size(int area){return area>=720?19.:area>=520?16.:14.;}
int main(){
    const struct Sample { bool ja; const char* full; const char* compact; } samples[]={
        {false,"Level matched: +3.2 dB","Matched +3.2 dB"},
        {false,"Levels rematched: −12.8 dB","Rematched −12.8 dB"},
        {false,"Still 1.4 dB short","Still 1.4 dB short"},
        {true,"音量を合わせました +3.2 dB","音量合わせ +3.2 dB"},
        {true,"音量を合わせ直しました −12.8 dB","音量の再調整 −12.8 dB"},
        {true,"あと 1.4 dB 足りません","あと 1.4 dB 足りません"},
    };
    unsigned passed=0;
    std::printf("editor\tbody\tlanguage\tsystem_font_size\tbudget\tfull_approx\tcompact_approx\tprojection\n");
    for(int w:{248,300,600,900}){
        const int a=w==248?w:shellLayout(Role::post,
            w==300?sizePresets[0]:w==600?sizePresets[3]:sizePresets[4],GuidePresence::absent).body.width;
        for(const auto& s:samples){
            const auto full=width(s.full,s.ja,size(a));
            const auto compact=width(s.compact,s.ja,size(a));
            const auto b=budget(a,s.ja);
            const auto fitsFull=full+4<=b,fitsCompact=compact+4<=b;
            passed+=fitsFull||fitsCompact;
            std::printf("%d\t%d\t%s\t%.1f\t%d\t%.1f\t%.1f\t%s\n",w,a,s.ja?"JA":"EN",size(a),b,full,compact, fitsFull?"full":fitsCompact?"compact":"label-only");
        }
    }
    std::fprintf(stderr,"%u/24 system-font width estimates\n",passed);
    return passed!=24;
}
