#include "../../src/signal/PassiveObservation.h"
#include <iostream>
using namespace hypha::signal_product;
#define OK(x) do { if (!(x)) { std::cerr << "failed at " << __LINE__ << '\n'; return 1; } } while(false)
int main()
{
    PassiveObservation diagnostic;
    constexpr Word stamp=1'000'000'000;
    NativeBlockFacts block{};
    block.tick=stamp; block.prepare=12; block.position=0; block.render=0; block.frames=480;
    block.rate=48000; block.channels=2; block.wrapper=2; block.precision=32;
    block.transport=1; block.recording=1; block.positionValid=1; block.source=1;
    auto feed=[&](int mode,unsigned count) {
        for (unsigned i=0;i<count;++i) {
            const hypha::Vst3RawBlockTiming raw{mode,block.tick+31415926,true};
            diagnostic.observeNativeBlock(block,raw);
            block.tick+=10'000'000;block.render+=480;
        }
    };
    auto geometry=[&](unsigned pid,Word now,ObservedStoppedGeometryV1& value) {
        HostEvidence host{};
        return diagnostic.read(host,now) && diagnostic.readCubaseGeometry(host,pid,now,value);
    };
    ObservedStoppedGeometryV1 seen{};
    feed(0,8);
    OK(!geometry(32488,block.tick,seen)); // not armed just because host called processing
    diagnostic.armCubaseGeometryObservation();
    feed(1,8); OK(!geometry(32488,block.tick,seen)); // kPrefetch is not realtime
    feed(2,8); OK(!geometry(32488,block.tick,seen)); // kOffline even with same continuous positions
    feed(-1,8); OK(!geometry(32488,block.tick,seen)); // unknown mode is never optimistic
    feed(0,7); OK(!geometry(32488,block.tick,seen)); // a bounded 8-block contiguous window
    feed(0,1); OK(geometry(32488,block.tick,seen));
    OK(seen.frames==480 && seen.rate==48000 && seen.endRender-seen.firstRender==3840);
    OK(seen.hostContinuousTimeValid && seen.blockMode==CubaseSchedulingMode::realtime);
    OK(!geometry(0,block.tick,seen));
    OK(!geometry(32488,block.tick+101'000'000,seen)); // don't reuse aged geometry
    block.source=0; feed(0,60); OK(!geometry(32488,block.tick,seen)); // relative receipt ≠ native clock
    block.source=1; feed(0,8); OK(geometry(32488,block.tick,seen));
    ++block.position; feed(0,1); OK(!geometry(32488,block.tick,seen)); // seek not a continuation
    feed(0,7); OK(geometry(32488,block.tick,seen));
    block.offline=1; feed(0,1); OK(!geometry(32488,block.tick,seen));
    std::cout << "480-frame Cubase analogue: native realtime geometry only, prefetch/unknown/offline/stale/seek denied.\n";
}
