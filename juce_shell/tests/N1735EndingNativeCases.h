#pragma once
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <new>
// Included in the same namespace as StalledEndpoints; uses the actual ProductEndpoint path.
// How a take can end, each one as the plug-in really meets it: a flag or a shape in the next
// blocks, a changed host identity in the next window tick, a destroyed instance. Where the
// plug-in itself withdraws the run (a restored state, an offline render, a changed format),
// the case makes that same call and then goes on with the blocks that follow it.
enum class N1735Ending { complete, stop, play, closeEditor, closeProject, detachPre,
    detachPost, duplicate, bypass, record, offline, rateChange, bufferChange, deviceChange,
    audioGap, preTimeout };
// One block of ordinary sound through POST; the clock goes on by its length.
template<class Sample>
juce::AudioBuffer<Sample> n1735Block (StalledEndpoints& pair, int frames, std::uint8_t wrapper, bool playing)
{
    using namespace hypha;
    juce::AudioBuffer<Sample> pcm (2,frames);
    for (int ch=0;ch<2;++ch) for(int i=0;i<frames;++i)
        pcm.setSample(ch,i,static_cast<Sample>((i%31-15)*.001+(ch ? .125 : -.125)));
    HostProcessClock at{};
    at.playing=playing;
    at.hasPosition=true;at.clockSource=KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;at.positionSamples=4800;
    at.auxiliary={pair.render,static_cast<AuxiliaryClockSource>(pair.postId.host.clockSource),true};
    const auto& h=pair.postId.host;
    pair.post.process(pcm,at,pair.clock.nanos(),h.prepare,h.rate,wrapper,true,2,playing ? 2 : 1,false,false,false,false);
    pair.clock.advanceBlock(frames,h.rate);pair.render+=frames;
    return pcm;
}
// The sound of the chain never reaches the speakers before the press.
inline void n1735MutedBlocks (StalledEndpoints& pair)
{
    for(int i=0;i<20;++i)
        require(n1735Block<float>(pair,1024,pair.postId.host.wrapper,false).getMagnitude(0,1024)==0.f,
                "N1735 a POST made anew is muted from its first sample on");
}
// The press returns the output from zero over 20 ms, never at once at its full level, and
// it counts as returned only when the whole rise is over.
template<class Sample>
void n1735FirstPlayback (StalledEndpoints& pair, int frames, std::uint8_t wrapper)
{
    const auto length=static_cast<int>(std::round(pair.postId.host.rate*.02));
    int at=0;
    for(;at<length;at+=frames)
    {
        require(! pair.post.postOutputReturned(),"N1735 not returned before the rise is over");
        const auto pcm=n1735Block<Sample>(pair,frames,wrapper,true);
        for(int ch=0;ch<2;++ch) for(int i=0;i<frames;++i)
        {
            const auto original=static_cast<Sample>((i%31-15)*.001+(ch ? .125 : -.125));
            const auto phase=std::min(1.,double(at+i)/length);
            const auto expected=original*static_cast<Sample>(.5-.5*std::cos(juce::MathConstants<double>::pi*phase));
            require(std::abs(pcm.getSample(ch,i)-expected)<=1.0e-7,"N1735 the first 20 ms of playback must rise from zero");
        }
    }
    require(pair.post.postOutputReturned(),"N1735 returned once the rise is over");
}
// A POST that has come back is what it was before: every sample passes as it is.
template<class Sample>
void n1735OrdinaryPlayback (StalledEndpoints& pair, int frames, std::uint8_t wrapper)
{
    require(pair.post.postOutputReturned(),"N1735 returned by itself, and the rise is over");
    const auto pcm=n1735Block<Sample>(pair,frames,wrapper,true);
    for(int ch=0;ch<2;++ch) for(int i=0;i<frames;++i)
        require(juce::exactlyEqual(pcm.getSample(ch,i),static_cast<Sample>((i%31-15)*.001+(ch ? .125 : -.125))),"N1735 ordinary playback passes unchanged");
}
// An instance is destroyed, and another one takes its place (undo, reload, a new insert).
inline void n1735Replace (hypha::signal_product::ProductEndpoint& e)
{
    using Endpoint=hypha::signal_product::ProductEndpoint;
    e.~Endpoint();
    new (&e) Endpoint;
}
inline void n1735End (StalledEndpoints& pair,N1735Ending ending)
{
    using namespace hypha::signal_product;
    using C=wait_cause::Cause;
    const auto on=[&](auto change) { change(pair.told); pair.play(6); };
    switch(ending) {
    // The whole SIGNAL run to its last result, with the presses its user makes: an AUTO run
    // goes on into its next take after each result, and no press is accepted there.
    case N1735Ending::complete: {
        NativeResult result{};
        Word sequence=1;
        bool done=false;
        for(int i=0;i<12000 && !done;++i){
            if(i%5==0){
                pair.tick();
                done=pair.post.takeResult(result) && result.count==3;
                if(!done && pair.pressOnceReady(sequence+1)) ++sequence;
            }
            stoppedRealTime();
            // Once the result is there POST may come back by itself: sound is put in, and the block that does it rises from zero.
            if(done) pair.postIn=.25f;
            const bool was=pair.post.ownsPostOutput();
            pair.block();
            if(done && was && !pair.post.ownsPostOutput())
                require(pair.postFirst==0.f && pair.postOut>0.f,"N1735 the return without a press rises from zero as well");
        }
        pair.postIn=0.f;
        if(!done){
            (void)pair.post.inspectCurrent(pair.state);
            std::cout << "N1735 not completed: result " << result.count << ", stage " << int(pair.state.stage) << ", ready "
                      << int(pair.state.ready) << ", revoked " << int(pair.state.revoked) << ", presses " << sequence << ", PRE " << pair.preOut
                      << ", muted " << pair.post.ownsPostOutput() << ", cause " << int(wait_cause::endpointLatch.take().cause) << std::endl;
        }
        require (sequence == 2, "two presses for the entire SIGNAL measurement");
        require(done && result.run!=0,"N1735 completion fixture needs actual result");
        std::cout << "N1735 completed, still muted " << pair.post.ownsPostOutput() << std::endl;
        break;
    }
    case N1735Ending::stop: require(pair.post.userAction(hypha::signal_measure::NativeCallback::UserAction::stop,2),"N1735 stop accepted");break;
    case N1735Ending::play: on([](auto& t){ t.transport=2; });break;
    case N1735Ending::record: on([](auto& t){ t.transport=2; t.recording=true; });break;
    case N1735Ending::bypass: on([](auto& t){ t.bypass=true; });break;
    case N1735Ending::bufferChange: on([](auto& t){ t.frames=512; });break;
    case N1735Ending::closeEditor: pair.stall(10100);break; // no editor ticks, audio continues
    case N1735Ending::closeProject:
        pair.pre.invalidateForNativeRelease(C::stateRestored);pair.post.invalidateForNativeRelease(C::stateRestored);
        n1735Replace(pair.pre);n1735Replace(pair.post);break;
    case N1735Ending::detachPre: n1735Replace(pair.pre);pair.play(6);break;
    case N1735Ending::detachPost: n1735Replace(pair.post);break;
    case N1735Ending::duplicate: {
        // The copy is made during the mute: muted as well, and back with the same press.
        auto copy=std::make_unique<ProductEndpoint>();
        auto id=pair.postId;put(id.instance,"stallcopy");
        juce::AudioBuffer<float> pcm(2,256);
        const auto heard=[&]{
            pcm.clear();pcm.setSample(0,0,.5f);pcm.setSample(0,255,.5f);
            hypha::HostProcessClock at{};
            copy->process(pcm,at,pair.clock.nanos(),id.host.prepare,id.host.rate,id.host.wrapper,true,2,1,false,false,false,false);
            return pcm.getMagnitude(0,256);
        };
        copy->observedHostAt(pair.clock.nanos());copy->service(id,nullptr);
        require(heard()==0.f,"N1735 a copy made during the mute is muted");
        require(pair.post.userAction(hypha::signal_measure::NativeCallback::UserAction::stop,2),"N1735 stop accepted");
        pair.play(6);
        require(pair.post.releaseOutput(),"N1735 the press must be accepted with a copy");
        require(heard()>0.f && pcm.getSample(0,0)==0.f,"N1735 the copy comes back from zero");
        break;
    }
    case N1735Ending::offline: pair.pre.invalidateForNativeRelease(C::offlineRender);pair.post.invalidateForNativeRelease(C::offlineRender);break;
    case N1735Ending::rateChange:
        pair.pre.invalidateForNativeRelease(C::formatChange);pair.post.invalidateForNativeRelease(C::formatChange);
        for(auto* id:{&pair.preId,&pair.postId}){id->host.rate=44100;++id->host.prepare;}
        pair.play(6);break;
    case N1735Ending::deviceChange:
        for(auto* id:{&pair.preId,&pair.postId})id->host.deviceIdentity=8;
        pair.play(6);break;
    case N1735Ending::audioGap: pair.clock.advance(std::chrono::milliseconds(2100));pair.play(1);break;
    case N1735Ending::preTimeout: pair.clock.advance(std::chrono::milliseconds(10100));pair.play(1);break;
    }
}
// Every ending in two formats of the block after it; the whole matrix with KIRIN_N1735_STRICT.
inline void verifyN1735EndingNativeMatrix(hypha::signal_product::EndpointIdentity id)
{
    using namespace hypha::signal_product;
    const auto host=describedStopped(id,"Logic Pro","AUHostVersion 0x000c0400",1);
    constexpr N1735Ending endings[]{N1735Ending::complete,N1735Ending::stop,N1735Ending::play,
        N1735Ending::closeEditor,N1735Ending::closeProject,N1735Ending::detachPre,N1735Ending::detachPost,
        N1735Ending::duplicate,N1735Ending::bypass,N1735Ending::record,N1735Ending::offline,N1735Ending::rateChange,
        N1735Ending::bufferChange,N1735Ending::deviceChange,N1735Ending::audioGap,N1735Ending::preTimeout};
    int index=0;
    const char* selected=std::getenv("KIRIN_N1735_CASE");
    const bool all=std::getenv("KIRIN_N1735_STRICT")!=nullptr;
    for(auto ending:endings) for(int wrapper:{1,2,3}) for(int frames:{64,512,2048}) for(int precision:{32,64}){
        const int current=index++;
        if(selected ? std::atoi(selected)!=current : ! all && current%18!=2 && current%18!=15) continue;
        std::cout << "N1735 case " << current << " ending " << int(ending) << " next format " << wrapper << "/" << precision << "/" << frames << std::endl;
        StalledEndpoints pair(host,"2f1c2a4e-bbbb-4c8e-9d2b-0a1b2c3d4e6a",ending==N1735Ending::complete);
        pair.through=true;
        pair.playUntilPressable();require(pair.wasReady,"N1735 actual ready offer");
        require(pair.pressOnceReady (1),"N1735 actual start accepted");
        for(int i=0;i<600 && pair.preOut==0.0f && !pair.wasRevoked;++i){stoppedRealTime();pair.play(1);}
        require(pair.preOut>0.0f && pair.post.ownsPostOutput(),"N1735 requires audible test signal and owning POST");
        require(!pair.post.releaseOutput(),"N1735 no press before the take has ended");
        n1735End(pair,ending);
        // A POST made anew knows only from its first block on what it has to keep muted.
        if(ending==N1735Ending::closeProject || ending==N1735Ending::detachPost) n1735MutedBlocks(pair);
        require(pair.post.ownsPostOutput() || ending==N1735Ending::complete || ending==N1735Ending::duplicate,"N1735 POST waits for the press");
        // A completed take may have returned POST by itself by now: then there is nothing left to press.
        const bool returned=ending==N1735Ending::complete && ! pair.post.ownsPostOutput();
        if(ending!=N1735Ending::duplicate && ! returned) require(pair.post.releaseOutput(),"N1735 the press must be accepted"); // explicit restoration
        if(returned)
        {
            if(precision==32)n1735OrdinaryPlayback<float>(pair,frames,static_cast<std::uint8_t>(wrapper));
            else n1735OrdinaryPlayback<double>(pair,frames,static_cast<std::uint8_t>(wrapper));
        }
        else if(precision==32)n1735FirstPlayback<float>(pair,frames,static_cast<std::uint8_t>(wrapper));
        else n1735FirstPlayback<double>(pair,frames,static_cast<std::uint8_t>(wrapper));
    }
}
