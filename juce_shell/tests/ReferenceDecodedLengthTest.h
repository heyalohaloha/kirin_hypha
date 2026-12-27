#pragma once

// The native reader's published length is lowered only at physical EOF.
// Silent actual samples count; the manufactured upper limit does not.
class EstimatedLengthReader final : public juce::AudioFormatReader
{
public:
    EstimatedLengthReader(juce::int64 estimate,juce::int64 actualIn,unsigned channels)
        : AudioFormatReader(nullptr,"test-only estimate"), actual(actualIn)
    {
        sampleRate=48000;numChannels=channels;bitsPerSample=32;
        usesFloatingPointData=true;lengthInSamples=estimate;
    }
    bool readSamples(int* const* dst,int channels,int offset,juce::int64 at,int n) override
    {
        if(at+n>actual) lengthInSamples=std::min(lengthInSamples,actual);
        for(int c=0;c<channels;++c) if(dst[c]) std::fill_n(dst[c]+offset,n,0);
        return true;
    }
private:
    juce::int64 actual;
};
void testEstimatedLengthBoundary()
{
    using namespace hypha::reference_audition;
    for(const auto ch:{1u,2u}) for(const auto delta:{-24000,0,24000})
    {
        EstimatedLengthReader r(115200+delta,115200,ch);
        require(countDecodedFrames(r)==115200,"physical length overrides estimate, silence retained");
    }
    EstimatedLengthReader empty(48000,0,1), bound(1,480002,2);
    require(!countDecodedFrames(empty),"empty decode rejected");
    require(!countDecodedFrames(bound),"not observed EOF at expanded cap is rejected");
    RuntimeSource s;
    s.audio.totalSampleFrames=115200;s.sourceFileSha256="test hash";
    s.decodedSampleFrames=91200;s.decodedForSha256="different hash";
    require(s.effectiveSampleFrames()==115200 && !s.actualMeasurementRequired(),"cannot reuse another hash");
    s.decodedForSha256=s.sourceFileSha256;
    require(s.effectiveSampleFrames()==91200 && s.actualMeasurementRequired(),"verified actual frames");
    require(s.effectiveCueEnd(110000)==91200,"cue cannot play padded tail");
    s.decodedSampleFrames=114048;
    require(!s.actualMeasurementRequired(),"exact one packet retains original facts");
    s.decodedSampleFrames=114047;
    require(s.actualMeasurementRequired(),"one more sample replaces old facts");
    s.audio.sampleRateHz=48000;s.decodedSampleFrames=96000;
    require(s.effectiveCueEnd(115200,48000)==96000,"whole Cue ends at the decoded end");
    require(s.effectiveCueEnd(230400,96000)==192000,"a Cue in another rate keeps its own units");
    require(s.effectiveCueEnd(100000,96000)==100000,"a Cue inside the song is untouched");
    s.decodedSampleFrames=115200;
    require(s.effectiveCueEnd(230400,96000)==230400 && s.effectiveCueEnd(500000,48000)==500000,
        "an exact file never changes a Cue");
}
