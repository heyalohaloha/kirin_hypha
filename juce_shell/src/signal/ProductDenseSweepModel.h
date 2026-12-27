#pragma once
#include "ProductDenseSweepApi.h"
#include <memory>
#include <cmath>
namespace hypha::signal_product
{
enum class DenseSweepState : std::uint8_t { missing, measured, lowResolution, outsideRange, tailCut };
struct DenseSweepDisplayPoint
{
    double hz{}, lineDb{}, phaseRad{}, delayMs{}, coherence{};
    DenseSweepState state=DenseSweepState::missing;
    bool numericAvailable() const noexcept {return state==DenseSweepState::measured;}
    bool lineAvailable() const noexcept {return state==DenseSweepState::measured||state==DenseSweepState::lowResolution;}
    const char* reason() const noexcept
    {return state==DenseSweepState::tailCut?"The sweep ended before this frequency settled.":state==DenseSweepState::lowResolution?"INSUFFICIENT RESOLUTION":state==DenseSweepState::outsideRange?"OUTSIDE SWEEP RANGE":state==DenseSweepState::missing?"NO QUALIFIED RESPONSE":"";}
};
struct DenseSweepModel
{
    std::uint64_t run{},session{},generation{},sweepPlan{},sweepReceipt{},pinkPlan{},pinkReceipt{};
    std::array<DenseSweepDisplayPoint,241> rows{};
};
inline bool decodeDenseSweep(const NativeDenseSweep& in,DenseSweepModel& out) noexcept
{
    if(in.version!=1||in.bytes!=sizeof(in)||in.count!=241||in.rate<8000||in.rate>384000||!in.run||!in.session||!in.generation||
       !in.sweepReceipt||!in.pinkReceipt||!in.sweepPlan||!in.pinkPlan||
       in.sweepReceipt==in.pinkReceipt||in.sweepPlan==in.pinkPlan)return false;
    DenseSweepModel result;
    result.run=in.run;result.session=in.session;result.generation=in.generation;
    result.sweepPlan=in.sweepPlan;result.sweepReceipt=in.sweepReceipt;result.pinkPlan=in.pinkPlan;result.pinkReceipt=in.pinkReceipt;
    double prior=0;
    for(std::size_t i=0;i<in.rows.size();++i){
        const auto& p=in.rows[i];auto& q=result.rows[i];
        if(!std::isfinite(p.nominalHz)||p.nominalHz<=prior||p.nominalHz<20||p.nominalHz>20000)return false;
        prior=p.nominalHz;q.hz=p.nominalHz;
        if(p.flags==3){if(p.count||p.observedHz!=0.||p.gainDb!=0.||p.alignedPhase!=0.||p.rawPhase!=0.||p.delaySeconds!=0.||p.coherence!=0.)return false;q.state=DenseSweepState::tailCut;continue;}
        if(!p.flags){if(p.nominalHz>.96*.45*in.rate)q.state=DenseSweepState::outsideRange;continue;}
        if(p.nominalHz>.96*.45*in.rate||(p.flags!=1&&p.flags!=2)||p.count!=3||p.observedHz!=p.nominalHz||
           !std::isfinite(p.gainDb)||!std::isfinite(p.alignedPhase)||!std::isfinite(p.rawPhase)||!std::isfinite(p.delaySeconds)||
           !(p.coherence>=.9&&p.coherence<=1.))return false;
        q.lineDb=p.gainDb;q.phaseRad=p.rawPhase;q.delayMs=p.delaySeconds*1000.;q.coherence=p.coherence;
        q.state=p.flags==2?DenseSweepState::lowResolution:DenseSweepState::measured;
    }
    out=result;return true;
}
// POST-local one-time read model. Must follow the ordinary PINK receipt read
// and match its complete identity; display consumers never synthesize a point.
std::unique_ptr<DenseSweepModel> takeDenseSweepModel(std::uint64_t serial,std::uint64_t run,
    std::uint64_t generation,std::uint64_t plan,std::uint64_t receipt) noexcept;
}
