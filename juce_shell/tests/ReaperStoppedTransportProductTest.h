#pragma once
#include "LiveTimingFixtureAccess.h"
#include "ProductTestClock.h"
#include "TestProcessorStorage.h"
#include <pluginterfaces/base/funknown.h>
#include <cstring>
#include <memory>
#include <string>

namespace hypha::tests::reaper_stopped_transport
{
// REAPER VST3 while stopped: blocks arrive, the ProcessContext is not reported, and only the
// public REAPER API knows the play state. The host interface is the only thing simulated.
struct Project { int state = 0; bool alive = true; };

class ReaperApiHost final : public Steinberg::FUnknown
{
public:
    inline static ReaperApiHost* current = nullptr;
    Project first, second;
    Project* parent = &first;
    bool hasPlayState = true;
    bool answersDevice = false;
    // One ordinary stereo track below the master, holding PRE and POST as FX 1 and 2.
    bool answersTrack = false;
    inline static Project track, master;
    ReaperApiHost() { current = this; }
    ~ReaperApiHost() { current = nullptr; }
    Steinberg::tresult PLUGIN_API queryInterface (const Steinberg::TUID iid, void** out) override
    {
        constexpr Steinberg::TUID reaperId = INLINE_UID (0x79655E36, 0x77EE4267, 0xA573FEF7, 0x4912C27C);
        *out = nullptr;
        if (std::memcmp (iid, reaperId, sizeof reaperId) != 0) return Steinberg::kNoInterface;
        *out = this; return Steinberg::kResultOk;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1; }
    Steinberg::uint32 PLUGIN_API release() override { return 1; }
    virtual void* PLUGIN_API getReaperApi (const char* name)
    {
        if (std::strcmp (name, "ValidatePtr2") == 0)
            return reinterpret_cast<void*> (+[] (void*, void* pointer, const char*)
                { return static_cast<Project*> (pointer)->alive; });
        // The open audio device, as REAPER reports it to a plug-in.
        if (answersDevice && std::strcmp (name, "GetAudioDeviceInfo") == 0)
            return reinterpret_cast<void*> (+[] (const char* key, char* out, int size) -> bool
            {
                const char* value = std::strcmp (key, "BSIZE") == 0 ? "512" : std::strcmp (key, "SRATE") == 0 ? "48000"
                    : std::strcmp (key, "IDENT_OUT") == 0 ? "Test output" : std::strcmp (key, "MODE") == 0 ? "CoreAudio" : nullptr;
                if (value == nullptr || static_cast<int> (std::strlen (value)) >= size) return false;
                std::strcpy (out, value);
                return true;
            });
        if (std::strcmp (name, "GetPlayStateEx") == 0 && hasPlayState)
            return reinterpret_cast<void*> (+[] (void* project) { return static_cast<Project*> (project)->state; });
        if (answersTrack)
        {
            if (std::strcmp (name, "GetMasterTrack") == 0)
                return reinterpret_cast<void*> (+[] (void*) -> void* { return &master; });
            if (std::strcmp (name, "GetParentTrack") == 0)
                return reinterpret_cast<void*> (+[] (void*) -> void* { return nullptr; });
            if (std::strcmp (name, "GetProjectStateChangeCount") == 0)
                return reinterpret_cast<void*> (+[] (void*) -> int { return 1; });
            if (std::strcmp (name, "GetMediaTrackInfo_Value") == 0)
                return reinterpret_cast<void*> (+[] (void*, const char* key) -> double
                {
                    return std::strcmp (key, "I_NCHAN") == 0 ? 2.0
                        : std::strcmp (key, "D_VOL") == 0 || std::strcmp (key, "B_MAINSEND") == 0 ? 1.0 : 0.0;
                });
        }
        return nullptr;
    }
    virtual void* PLUGIN_API getReaperParent (Steinberg::uint32 selector)
    { return selector == 3 ? parent : selector == 1 && answersTrack ? &track : nullptr; }
    virtual void* PLUGIN_API reaperExtended (Steinberg::uint32, void*, void*, void*) { return nullptr; }
};

struct UnreportedPlayHead final : juce::AudioPlayHead
{
    bool claimsPlaying = false;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setTimeInSamples (0);
        info.setIsPlaying (claimsPlaying);
        return info;
    }
};

struct Rig
{
    ProductTestClock& clock;
    ReaperApiHost api;
    UnreportedPlayHead playHead;
    std::unique_ptr<KirinHyphaProcessorBase> processor;
    juce::AudioBuffer<float> audio { 1, 512 };
    juce::MidiBuffer midi;
    Rig (ProductTestClock& c, KirinHyphaProcessorBase::Role role, bool reaper) : clock (c)
    {
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        processor = std::make_unique<KirinHyphaProcessorBase> (role);
        if (reaper) processor->getVST3ClientExtensions()->setIHostApplication (&api);
        processor->setPlayHead (&playHead);
        prepareFixtureProcessor (*processor, 48000, 512);
    }
    ~Rig() { processor->getVST3ClientExtensions()->setIHostApplication (nullptr); processor->releaseResources(); }
    // 512 frames are 10.7 ms; the service runs at least every 50 ms, as the product timer does.
    void run (int blocks, bool service = true)
    {
        for (int i = 0; i < blocks; ++i)
        {
            if (service && i % 4 == 0) LiveTimingFixtureAccess::service (*processor);
            audio.clear();
            processor->processBlock (audio, midi);
            clock.advanceBlock (512, 48000);
        }
    }
    std::string reason() { return LiveTimingFixtureAccess::signalObstruction (*processor); }
};

template <class Require> void verify (Require require)
{
    ProductTestClock clock;
    using Role = KirinHyphaProcessorBase::Role;
    const std::string unverified = "BLOCKED AU TRANSPORT", playing = "BLOCKED PLAYING";
    {
        Rig plain (clock, Role::Post, false);
        plain.run (80);
        require (plain.reason() == unverified, "a host without the REAPER API stays unverified");
    }
    for (const auto role : { Role::Post, Role::Pre })
    {
        Rig rig (clock, role, true);
        const auto stopped = [&] { const auto why = rig.reason(); return why != unverified && why != playing
            && LiveTimingFixtureAccess::stoppedEvidence (*rig.processor); };
        rig.run (80);
        require (stopped(), "REAPER's own stopped state is accepted and passes on to the next condition");
        for (const int state : { 1, 5 })
        {
            rig.api.first.state = state;
            rig.run (8);
            require (rig.reason() == playing, "play and record are playback, not an unverified stop");
        }
        for (const int state : { 2, 6 })
        {
            rig.api.first.state = state;
            rig.run (8);
            require (rig.reason() == unverified && ! LiveTimingFixtureAccess::stoppedEvidence (*rig.processor),
                     "pause is neither stopped nor playing, so no measurement starts");
        }
        rig.api.first.state = 0;
        rig.run (80);
        require (stopped(), "stopping after playback is verified again");
        rig.api.first.state = 1;
        rig.run (5);
        require (! LiveTimingFixtureAccess::stoppedEvidence (*rig.processor), "playback revokes within one service period");
        rig.api.first.state = 0;
        rig.run (80);
        // No stored REAPER state can age: each block asks REAPER itself, service or not.
        rig.run (60, false);
        require (stopped(), "a stop stays verified from REAPER's answer in each block, without the service");
        rig.api.first.state = 1;
        rig.run (1, false);
        require (rig.reason() == playing, "the very next block sees the playback REAPER reports");
        rig.api.first.state = 0;
        rig.run (80, false); // a new stop needs its half second of steady blocks again
        require (stopped(), "and the stop is verified again from the blocks alone, without the service");
        rig.api.parent = &rig.api.second;
        rig.run (1, false);
        require (rig.reason() == unverified, "the bound project's stop is not reused once this FX has left it");
        rig.api.parent = &rig.api.first;
        rig.run (80);
        rig.api.second.state = 1;
        rig.api.parent = &rig.api.second;
        rig.run (80);
        require (rig.reason() == playing, "only the project that holds this FX is read");
        rig.api.second.state = 0;
        rig.run (80);
        require (stopped(), "another project is verified from its own state");
        rig.api.parent = nullptr; rig.run (8);
        require (rig.reason() == unverified, "no parent project, no evidence");
        rig.api.parent = &rig.api.first; rig.api.first.alive = false; rig.run (8);
        require (rig.reason() == unverified, "a project REAPER rejects gives no evidence");
        rig.api.first.alive = true; rig.api.first.state = -1; rig.run (8);
        require (rig.reason() == unverified, "an unknown state gives no evidence");
        rig.api.first.state = 0; rig.api.hasPlayState = false; rig.run (8);
        require (rig.reason() == unverified, "a missing API function keeps the unverified result");
        rig.api.hasPlayState = true; rig.run (80);
        require (stopped(), "the API returning restores the evidence");
        rig.playHead.claimsPlaying = true; rig.run (8);
        require (rig.reason() == unverified, "a context claiming playback contradicts the stop");
        rig.playHead.claimsPlaying = false;
        prepareFixtureProcessor (*rig.processor, 48000, 512);
        rig.run (1, false);
        require (! LiveTimingFixtureAccess::stoppedEvidence (*rig.processor), "a new preparation keeps no old stop");
        rig.run (80);
        require (stopped(), "the reprepared instance verifies again");
    }
}
}
