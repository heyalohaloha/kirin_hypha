#include "HyphaVuLiveTap.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cassert>
#include <cstdio>
#include <set>
#include <vector>

using namespace hypha::hybrid_vu;
namespace
{
std::vector<double> fields(const LiveReading& r)
{
    return {r.needles[0].value,r.needles[1].value,r.needles[0].velocity,
            r.needles[1].velocity,r.aheadSeconds};
}
struct PresentedFrameFixture
{
    // Test-side, independent of the capture object and its timestamp.
    std::int64_t presentedFrame {};
    bool selectedExactReader {};
    bool currentScope {};
    bool fresh {};
};
std::int64_t select(const std::set<std::int64_t>& physicallySampled, PresentedFrameFixture proof)
{
    if (!proof.selectedExactReader || !proof.currentScope || !proof.fresh) return -1;
    auto pos=physicallySampled.upper_bound(proof.presentedFrame);
    return pos==physicallySampled.begin() ? -1 : *--pos;
}
}
int main()
{
    unsigned rows=0, exactV1Projection=0, smallNonV2=0;
    for (const int rate : {44100,48000,96000})
    for (const int frames : {512,1024,2048,4096,8192,16384,32768})
    for (const int channels : {1,2}) {
        LiveTap v1, twin;
        for (auto* p : {&v1,&twin}) { p->prepare(rate,frames); p->setEnabled(true); }
        std::vector<float> input(static_cast<std::size_t>(frames)*channels);
        std::set<std::int64_t> retained;
        std::size_t legacy=0;
        bool large=frames==16384 || frames==32768;
        for (int first=0;first<rate;first+=frames) {
            for (int i=0;i<frames;++i)
                for(int k=0;k<channels;++k)
                    input[static_cast<std::size_t>(i)*channels+k]= ((i+first)/97%4)*.031f*(k+1);
            Vu49SampleCheckpoints block;
            std::vector<double> oldValues, bothValues;
            const auto stamp=1000000000ull + (1000000000ull*static_cast<unsigned>(first))/rate;
            const auto push=[&](LiveTap& t,std::vector<double>& values,Vu49SampleCheckpoints* b) {
                t.pushWithSlices(input.data(),frames,channels,true,true,first,stamp,true,true,
                   [&](const LiveReading& r) noexcept { const auto f=fields(r); values.insert(values.end(),f.begin(),f.end()); },b);
            };
            push(v1,oldValues,nullptr); push(twin,bothValues,&block);
            assert(oldValues==bothValues && fields(v1.reading())==fields(twin.reading()));
            legacy=std::max(legacy,oldValues.size()/5);
            ++exactV1Projection;
            if(!large) { assert(!block.valid && block.used==0); ++smallNonV2; continue; }
            assert(block.valid && block.used==49 && block.firstFrame==static_cast<unsigned>(first));
            for(const auto& p:block.points)
                retained.insert(first+p[0]);
        }
        if(!large) {
            assert(retained.empty());
            std::printf("%d\t%d\t%d\t%zu\t0\t0\t0\t0\n",rate,frames,channels,legacy);
            continue;
        }
        ++rows;
        unsigned countAt[2]{};
        std::int64_t worstAt[2]{};
        for (const int cadence : {12,16}) {
            const auto ci=cadence==12 ? 0 : 1;
            std::set<std::int64_t> displayed;
            for (int ms=cadence;ms<=1000;ms+=cadence) {
                PresentedFrameFixture f{static_cast<std::int64_t>(rate)*ms/1000,true,true,true};
                const auto p=select(retained,f);
                assert(p>=0 && f.presentedFrame>=p);
                assert(select(retained,{f.presentedFrame,true,true,false})<0);
                assert(select(retained,{f.presentedFrame,false,true,true})<0);
                assert(select(retained,{f.presentedFrame,true,false,true})<0);
                displayed.insert(p);
                worstAt[ci]=std::max(worstAt[ci],f.presentedFrame-p);
            }
            countAt[ci]=static_cast<unsigned>(displayed.size());
            assert(displayed.size()>30);
        }
        assert(select(retained,{-1,true,true,true})<0);
        std::printf("%d\t%d\t%d\t%zu\t49\t%u\t%u\t%.3f\n",rate,frames,channels,legacy,countAt[0],countAt[1],
                    1000.*static_cast<double>(std::max(worstAt[0],worstAt[1]))/rate);
    }
    assert(rows==12);
    std::printf("isolated max-input rows=%u identical v1 numeric callback observations=%u small v2 omitted=%u\n",
                rows,exactV1Projection,smallNonV2);
}
