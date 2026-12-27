#include "../../src/u07q/CaptureReceiptCoverage.h"
#include <cassert>
#include <fstream>
#include <iostream>
#include <string>
using namespace hypha::u07q::capture_receipt;
using E = native::Event;
int main(int argc, char** argv)
{
    constexpr native::Binding binding{1,2,3,4,5,6};
    const auto r=[] (E e, std::uint64_t tick, std::int64_t at, std::uint32_t frames, std::uint32_t used=0)
    { return native::Receipt{1,2,3,4,5,6,tick,at,frames,used,e}; };
    const auto check=[&] (const auto& t, std::uint64_t p, std::uint64_t q) { return evaluate(t,binding,p,q); };
    const auto pre=r(E::preWrote,20,480,480,288), anchor=r(E::postClearAndCaptured,11,0,480),
        full=r(E::postClearAndCaptured,21,480,480), only=r(E::postCaptured,21,480,480),
        withoutCapture=r(E::postClear,21,480,480), late=r(E::postClearAndCaptured,31,960,480);
    using R=native::Receipt;
    assert(check(std::vector<R>{pre,anchor,full},10,40).state==State::valid);
    const auto shortfall=check(std::vector<R>{pre,anchor,only,late},10,40);
    assert(shortfall.state==State::captureWithoutExactClear && shortfall.missingFrames()==288);
    assert(check(std::vector<R>{pre,anchor,withoutCapture,late},10,40).state==State::postGap);
    assert(check(std::vector<R>{pre,full},10,40).state==State::noPrecedingClear);
    assert(check(std::vector<R>{pre,pre,anchor,full},10,40).state==State::preMissingOrDisjoint);
    assert(check(std::vector<R>{pre,anchor,full},20,40).state==State::preMissingOrDisjoint);
    auto other=full; ++other.epoch;
    assert(check(std::vector<R>{pre,anchor,other},10,40).state==State::postGap);
    if (argc > 1)
    {
        std::ifstream input(argv[1]); assert(input);
        for (std::string id; input >> id;)
        {
            std::size_t count; std::uint64_t press,release; input>>count>>press>>release;
            std::vector<R> trace;
            for (std::size_t i=0;i<count;++i)
            {
                unsigned e; std::uint64_t t; std::int64_t at; std::uint32_t frames,written;
                input>>e>>t>>at>>frames>>written;
                trace.push_back(r(static_cast<E>(e),t,at,frames,written));
            }
            const auto out=check(trace,press,release);
            std::cout<<id<<' '<<label(out.state)<<' '<<out.missingFrames()<<'\n';
        }
    }
}
