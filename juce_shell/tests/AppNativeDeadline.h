#pragma once
#include "AppCompareRefFixture.h"

inline bool nativeAppDeadline()
{
    using namespace hypha::tests::app_ref;
    using R = hypha::app_compare::RefOutput;
    constexpr std::uint64_t captured = 1000000000;
    for (bool silent : {false, true})
        for (int fault = 0; fault <= 5; ++fault)
        {
            R route;
            if (!route.armQuiescent ({identity,48000,1,stereo,200000000,true}, epoch)
                || !state (route,wire::State::audioValid,captured)) return false;
            route.publishMatch (hypha::app_compare::planMatch ({-23,-12,100,100,epoch},{-17,-6,100,100,epoch},epoch));
            route.select (true);
            // 5 ms of delay line and 5 ms of crossfade come before the block that is checked.
            for (std::uint64_t n = 0; n < 9; ++n)
                if (!pushSized (route,n+1,n*frames,captured+1,frames,silent?0:0x3e800000u,0)) return false;
            float l[frames]{}, r[frames]{};
            float* out[]{l,r};
            for (int n = 0; n < 8; ++n)
                if (!route.render (out,2,frames,48000,captured+199800000,{true,false,false,false,false,0},[]{})) return false;
            R::NativeWrite pending;
            std::uint64_t heard {};
            if (!route.render (out,2,frames,48000,captured+199800000,{true,false,false,false,false,0},
                               []{},&heard,&pending) || !pending.wrote || bool(heard) == silent) return false;
            if (fault == 2) route.stop();
            if (fault == 3) { route.select (false); route.select (true); }
            if (fault == 4 && !route.discardBufferedAfterSourceGap (epoch)) return false;
            if (fault == 5) route.chooseDifferentApp();
            double native = .12500000000000006;
            const auto original = native;
            const bool accepted = route.authorizeNative (pending,[&]{return captured+(fault == 1 ? 200200000 : 199900000);});
            if (accepted != (fault == 0)) return false;
            if (accepted)
                native = l[0];
            else if (route.silentInstead()) native = 0.;
            // fault 3: chosen again, not heard since that press. The DAW plays until the App is there.
            const double expected = ! fault ? l[0] : fault == 2 || fault == 3 || fault == 5 ? original : 0.;
            if (std::memcmp (&native, &expected, sizeof native) != 0) return false;
        }
    return true;
}
