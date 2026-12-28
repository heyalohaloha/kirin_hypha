#pragma once
// Included after PostReturnPcmCases.h by the existing synthetic processor harness.
// The measured pair is the qualified ProductEndpoint fixture. The two later POSTs are whole
// plug-ins, called as a DAW calls them: processBlock with doubles, in every rate and size.
template <typename Primary>
void verifyH799InheritedNativeEntry (const hypha::signal_product::EndpointIdentity& id,
                                     int channels, int frames, double rate, bool serial)
{
    using Processor = KirinHyphaProcessorBase;
    Primary at (id, "8f1c2a4e-aaaa-4c8e-9d2b-0a1b2c3d4e5f", 1024);
    require (at.stop(), "H799 primary stop is accepted in the existing qualified fixture");
    for (int n=0; n<20; ++n) {
        require (Primary::silent (at.block (at.pair.post)), "primary remains silent before explicit return");
        at.next();
    }
    struct Head : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p; p.setIsPlaying (false); p.setTimeInSamples (position);
            p.setKirinAuxiliaryClockSource (1); p.setKirinAuxiliaryClockSamples (position);
            return p;
        }
        std::int64_t position = 96000;
    } head;
    const auto make = [&] {
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        auto p = std::make_unique<Processor> (Processor::Role::Post);
        auto layout = p->getBusesLayout();
        const auto set = channels==1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        layout.inputBuses.set (0,set); layout.outputBuses.set (0,set);
        require (p->setBusesLayout (layout), "H799 actual mono or stereo buses");
        p->setProcessingPrecision (juce::AudioProcessor::doublePrecision);
        p->setPlayHead (&head);
        hypha::tests::prepareFixtureProcessor (*p, rate, frames);
        return p;
    };
    auto first=make(), second=make();
    juce::AudioBuffer<double> a(channels,frames), b(channels,frames);
    juce::MidiBuffer midi;
    const double exact = std::nextafter (0.25, 1.0); // cannot survive an intermediate float
    const auto fill = [&] (auto& buf) { for (int ch=0;ch<channels;++ch) for(int n=0;n<buf.getNumSamples();++n) buf.setSample(ch,n,exact); };
    const auto advance = [&] { at.pair.clock.advanceBlock (frames,rate); head.position+=frames; };
    const auto allZero = [] (const auto& buf) {
        for(int ch=0;ch<buf.getNumChannels();++ch) for(int n=0;n<buf.getNumSamples();++n)
            if(buf.getSample(ch,n)!=0.) return false;
        return true;
    };
    for (int n=0;n<3;++n)
    {
        fill(a); first->processBlock(a,midi);
        if(serial) b.makeCopyOf(a); else fill(b);
        second->processBlock(b,midi);
        require(allZero(a)&&allZero(b),"H799 both real double POSTs stay muted before return");
        advance();
    }
    // Real host no-sample/no-channel calls and a re-prepare cannot prove output.
    juce::AudioBuffer<double> noFrames(channels,0), noChannels(0,frames);
    first->processBlock(noFrames,midi); first->processBlock(noChannels,midi);
    for (double invalid : { std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity() }) {
        fill(a); a.setSample(0,0,invalid); first->processBlock(a,midi);
        require(allZero(a),"H799 nonfinite input cannot open the held output");
        advance();
    }
    const double alternate = rate == 44100. ? 96000. : 44100.;
    first->releaseResources(); first->prepareToPlay(alternate,frames);
    fill(a); first->processBlock(a,midi); require(allZero(a),"H799 changed rate cannot grant early output");
    at.pair.clock.advanceBlock(frames,alternate); head.position+=frames;
    first->releaseResources(); first->prepareToPlay(rate,frames);
    fill(a); first->processBlock(a,midi); require(allZero(a),"H799 re-prepare cannot grant early output");
    advance();
    require (Primary::release(at.pair.post), "H799 real qualified primary release accepted");
    double lastA=0.,lastB=0.;
    const int target = static_cast<int> (std::ceil (rate*.02));
    int count=0, firstUnityA=-1, firstUnityB=-1;
    const int budget=(target+frames-1)/frames+2;
    for(int k=0;k<budget;++k)
    {
        fill(a); first->processBlock(a,midi);
        if(serial) b.makeCopyOf(a); else fill(b);
        second->processBlock(b,midi);
        for(int n=0;n<frames;++n,++count)
        {
            const auto x=a.getSample(0,n), y=b.getSample(0,n);
            require(std::isfinite(x)&&std::isfinite(y)&&x>=lastA&&y>=lastB&&x<=exact&&y<=exact,"H799 bounded monotone restore");
            if(count==0) require(x==0.&&y==0.,"H799 first real native sample is zero");
            if(x==exact&&firstUnityA<0) firstUnityA=count;
            if(y==exact&&firstUnityB<0) firstUnityB=count;
            if(count>=target+frames)
                for(int ch=0;ch<channels;++ch) {
                    const double av=a.getSample(ch,n),bv=b.getSample(ch,n);
                    require(std::memcmp(&av,&exact,sizeof(exact))==0 && std::memcmp(&bv,&exact,sizeof(exact))==0,
                            "H799 true native bit identity after rise");
                }
            lastA=x; lastB=y;
        }
        // In the middle of the rise: a call that carries no sound spends nothing of it.
        for (auto* p : { first.get(), second.get() }) { p->processBlock(noFrames,midi); p->processBlock(noChannels,midi); }
        advance();
    }
    require(firstUnityA>=target-1&&firstUnityA<=target+frames&&firstUnityB>=target-1&&firstUnityB<=target+frames,
            "H799 20ms rise within one real callback");
    std::cout<<"H799 actual inherited double "<<channels<<"/"<<frames<<"/"<<rate
             <<" serial "<<serial<<" firstUnity "<<firstUnityA<<"/"<<firstUnityB<<"\n";
    // Finish both actual processors before releasing the primary fixture's clock.
    first->releaseResources(); second->releaseResources();
}
inline void verifyH799NativeEntryMatrix (const hypha::signal_product::EndpointIdentity& id)
{
    auto host=describedStopped(id,"Logic Pro","AUHostVersion 0x000c0400",1);
    host.host.precision=64;
    for(int channels:{1,2}) for(int frames:{64,128,512}) for(double rate:{44100.,96000.})
        verifyH799InheritedNativeEntry<ReturningPost<double>>(host,channels,frames,rate,false);
    verifyH799InheritedNativeEntry<ReturningPost<double>>(host,2,64,192000.,false);
    verifyH799InheritedNativeEntry<ReturningPost<double>>(host,2,64,192000.,true);
}
