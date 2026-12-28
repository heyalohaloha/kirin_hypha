#pragma once
#include <chrono>
// Included inside the test namespace; the .cpp includes the product headers at global scope.
#include <string>
// Included alongside StalledEndpoints. The twelve-second delay executes in the
// real ProductPair::nextStage on the existing receiptReader in this test build.
inline void verifyN1870SlowStageNative (hypha::signal_product::EndpointIdentity id)
{
    using namespace hypha::signal_product;
    using namespace std::chrono;
    const auto described = describedStopped (id, "Logic Pro", "AUHostVersion 0x000c0400", 1);
    StalledEndpoints pair (described, "72000123-aaaa-4c8e-9d2b-0a1b2c3d4e5f");
    const auto* api = kirin_hypha_product_signal_v1();
    pair.through = true;
    // Independent passive second track shares the real registry, not the stage mailbox.
    EndpointIdentity independent = described;
    put(independent.project,"74000123-cccc-4c8e-9d2b-0a1b2c3d4e5f");
    EndpointLease passive[2]{};
    for (int i=0;i<2;++i)
    {
        independent.post=static_cast<std::uint8_t>(i); put(independent.instance,i?"otherpst":"otherpre");
        passive[i].serial=api->registerEndpoint(&independent);
        require(passive[i].serial!=0,"N1870 register second independent track");
    }
    RunSpec spec{}; spec.plan=spec.revision=spec.automatic=1; spec.pair=passive[0].serial;
    put(spec.project,independent.project);put(spec.preId,"otherpre");
    require(api->preparePair(passive[1].serial,&spec)!=0,"N1870 prepare second passive offer");
    for(auto& port:passive)require(api->acquireTrial(port.serial,&port)&&api->publish(&port),"N1870 publish second passive offer");
    const auto feedPassive=[&]{
        const auto& h=independent.host;
        NativeBlockFacts f{}; f.tick=pair.clock.nanos(); f.prepare=h.prepare;
        f.positionValid=f.transport=f.recording=1;f.position=4800;f.render=pair.render;
        f.source=h.clockSource;f.wrapper=h.wrapper;f.channels=h.channels;f.rate=h.rate;f.frames=h.frames;f.precision=h.precision;
        api->observeInput(passive[1].serial,api->witnessIndex(passive[1].serial),&f,static_cast<std::uint8_t>(WitnessObservation::quiet));
        std::array<float,1024> l{},r{};
        for(const auto& port:passive){api->observeHost(port.serial,f.tick);api->process32(&port,&f,l.data(),r.data());}
    };
    for(int i=0;i<110;++i){feedPassive();pair.play(1);}
    pair.untilPressable([&](int){feedPassive();pair.play(1);});
    require(pair.wasReady,"N1870 initial offer ready");
    stageDelayJoinedForTest.store(false);
    stageDelayEnteredForTest.store(false);
    stageDelayFinishedForTest.store(false);
    stageDelayForTestMs.store(12000);
    require(pair.press(1),"N1870 explicit start");
    for(int i=0;i<1200 && !stageDelayEnteredForTest.load();++i)
    {
        stoppedRealTime(); feedPassive();
        const auto at=steady_clock::now(); api->collectRetired();
        require(steady_clock::now()-at < milliseconds(2000), "N1870 real collectRetired must not wait for stage work");
        const auto tickAt=steady_clock::now();pair.play(1);
        require(steady_clock::now()-tickAt < milliseconds(2000),"N1870 GUI timer must not run twelve-second stage");
    }
    require(stageDelayEnteredForTest.load(),"N1870 real worker enters injected twelve-second stage");
    const auto collectAt=steady_clock::now(); api->collectRetired();
    require(steady_clock::now()-collectAt < milliseconds(2000),"N1870 collect during slow worker");
    require(!stageDelayFinishedForTest.load(),"N1870 Stop is exercised during, not after, analysis");
    Status other{}; const auto otherAt=steady_clock::now();
    require(api->control(&passive[1],stop,passive[1].action,0,&other)!=0,"N1870 second track Stop during first analysis");
    require(steady_clock::now()-otherAt < milliseconds(2000),"N1870 other track Stop did not wait");
    const auto stopAt=steady_clock::now();
    require(pair.post.userAction(hypha::signal_measure::NativeCallback::UserAction::stop,0),"N1870 stop during slow worker");
    require(steady_clock::now()-stopAt < milliseconds(2000),"N1870 Stop command did not await analysis");
    pair.block(); require(pair.preOut == 0.0f,"N1870 no PRE output after Stop");
    const auto cancelledBy=steady_clock::now()+milliseconds(500);
    while(!stageDelayJoinedForTest.load() && steady_clock::now()<cancelledBy)
    {std::this_thread::sleep_for(milliseconds(1));api->collectRetired();}
    require(stageDelayFinishedForTest.load() && stageDelayJoinedForTest.load(),"N1870 cooperative stage exit and owner join <=500ms");
    require(steady_clock::now()-stopAt < milliseconds(500),"N1870 stage exits within cancellation bound");

    // Native registration/close churn uses the exact bridge. The earlier
    // simultaneous-active test remains responsible for physical measurement exclusion.
    std::atomic<unsigned> residual{};
    auto churn=[&](int worker){
        for(int i=worker;i<1000;i+=3){
            auto e=described; e.post=1; put(e.project,"73000123-bbbb-4c8e-9d2b-0a1b2c3d4e5f");
            const auto name="churn"+std::to_string(i); put(e.instance,name.c_str());
            const auto t=api->registerEndpoint(&e);
            if(!t){residual.fetch_add(1);continue;}
            Status status{}; EndpointLease stale{};stale.serial=t;
            (void)api->control(&stale,stop,1,0,&status); // stale Stop must not create another run
            api->detach(t); if(api->witnessIndex(t)!=WitnessBank::missing)residual.fetch_add(1);
        }
    };
    std::thread a(churn,0), b(churn,1), c(churn,2); a.join();b.join();c.join();
    require(residual.load()==0,"N1870 all 1000 churn registrations removed");
    for(const auto& port:passive)api->detach(port.serial);
    const auto until=steady_clock::now()+seconds(5);
    while(!stageDelayFinishedForTest.load() && steady_clock::now()<until){std::this_thread::sleep_for(milliseconds(1));api->collectRetired();}
    require(stageDelayFinishedForTest.load(),"N1870 test worker completed its injected delay before fixture teardown");
    stageDelayForTestMs.store(0);
}
