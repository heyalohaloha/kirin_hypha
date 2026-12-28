#pragma once
#include "TestProcessorStorage.h"
#include "LiveTimingFixtureAccess.h"
#include "reference_rt_probe.h"
#include <cmath>
#include <cstdint>
#include <vector>
#include <cstring>
#include <chrono>
#include <thread>
#include <stdexcept>
#include <iostream>
#include <new>
#include <memory>
namespace hypha::tests::precision
{
using Processor = KirinHyphaProcessorBase;
struct InterleaveTag { using Type = std::vector<float> Processor::*; friend Type field (InterleaveTag); };
struct ScratchTag { using Type = std::vector<float> Processor::*; friend Type field (ScratchTag); };
struct FramesTag { using Type = int Processor::*; friend Type field (FramesTag); };
template <class Tag, typename Tag::Type Member> struct Access
{ friend typename Tag::Type field (Tag) { return Member; } };
template struct Access<InterleaveTag, &Processor::interleaveScratch>;
template struct Access<ScratchTag, &Processor::precisionScratch>;
template struct Access<FramesTag, &Processor::precisionScratchFrames>;
inline void check (bool ok, const char* message) { if (! ok) throw std::runtime_error (message); }
struct Host final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    { PositionInfo info; info.setIsPlaying (true); info.setTimeInSamples (position); return info; }
    std::int64_t position = 0;
};
inline std::uint64_t dropped (Processor& processor)
{ return LiveTimingFixtureAccess::oversizedDrops (processor); }
inline void configure (Processor& processor, int channels, Host& host, bool doublePrecision)
{
    auto layout = processor.getBusesLayout();
    const auto set = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
    layout.inputBuses.set (0, set); layout.outputBuses.set (0, set);
    check (processor.setBusesLayout (layout), "precision fixture layout"); processor.setPlayHead (&host);
    processor.setProcessingPrecision (doublePrecision ? juce::AudioProcessor::doublePrecision : juce::AudioProcessor::singlePrecision);
    prepareFixtureProcessor (processor, 48000, 128);
    processor.spaceLive().setEnabled (true); // exercise the optional copy under the real RT heap probe
}
template<typename Sample>
inline void verifyDirectBypassedWithoutOwner (Processor& processor, int channels)
{
    juce::MidiBuffer midi;
    juce::AudioBuffer<Sample> buffer (channels, 128);
    const Sample expected = std::nextafter (Sample (0.125), Sample (1));
    for (int ch = 0; ch < channels; ++ch)
        for (int frame = 0; frame < 128; ++frame) buffer.setSample (ch, frame, expected);
    // Enter the wrapper's distinct bypass callback, not the automatable Bypass parameter.
    // Both first and repeated bypasses must preserve ordinary PCM with no owner.
    for (int i = 0; i < 3; ++i)
    {
        beginReferenceRtProbe();
        processor.processBlockBypassed (buffer, midi);
        const auto operations = endReferenceRtProbe();
        check (operations == 0, "direct bypass callback does not touch the C++ heap");
        for (int ch = 0; ch < channels; ++ch)
            for (int frame = 0; frame < 128; ++frame)
                check (std::memcmp (buffer.getReadPointer (ch) + frame, &expected, sizeof (Sample)) == 0,
                       "direct bypass without a measurement owner preserves the exact input bits");
        check (! processor.hasFreshHostStopForMaximumPeak(), "bypass is not a host Stop receipt");
    }
}
inline void verifyCase (Processor::Role role, int channels)
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    Processor single (role);
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    Processor dual (role); Host host;
    check (dual.supportsDoublePrecisionProcessing(), "processor advertises double precision");
    auto* bypass = dual.getBypassParameter();
    check (dual.getParameters().size() == 1 && dual.getParameters()[0] == bypass
           && bypass != nullptr && bypass->getName (32) == "Bypass"
           && bypass->getNumSteps() == 2 && bypass->getDefaultValue() == 0.0f,
           "only the unchanged Bypass parameter is host-automatable");
    const auto* identified = dynamic_cast<const juce::AudioProcessorParameterWithID*> (bypass);
    check (identified != nullptr && identified->paramID == "bypass" && identified->getVersionHint() == 1,
           "Host parameter identity and version hint remain stable");
    for (const float normalised : { 0.0f, 0.49f, 0.5f, 0.79f, 1.0f, 0.0f })
    {
        bypass->setValue (normalised);
        check (bypass->getValue() == (normalised >= 0.5f ? 1.0f : 0.0f),
               "normalized host read-back matches discrete audible bypass");
    }

    configure (single, channels, host, false); configure (dual, channels, host, true);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> emptyFloat (channels, 0); juce::AudioBuffer<double> emptyDouble (channels, 0);
    const auto floatBefore = LiveTimingFixtureAccess::heartbeat (single), doubleBefore = LiveTimingFixtureAccess::heartbeat (dual);
    single.processBlock (emptyFloat, midi); dual.processBlock (emptyDouble, midi);
    check (LiveTimingFixtureAccess::heartbeat (single) - floatBefore == 1
        && LiveTimingFixtureAccess::heartbeat (dual) - doubleBefore == 1, "zero-frame calls advance heartbeat in both precisions");
    for (bool extraPrecision : {false, true})
    {
        juce::AudioBuffer<float> a (channels, 128); juce::AudioBuffer<double> b (channels, 128);
        std::vector<double> expected;
        for (int ch = 0; ch < channels; ++ch)
            for (int f = 0; f < 128; ++f)
            {
                const float sample = 0.125f + static_cast<float> (ch * 128 + f) / 4096.0f;
                a.setSample (ch, f, sample);
                const double precise = extraPrecision ? std::nextafter (static_cast<double> (sample), 1.0) : sample;
                b.setSample (ch, f, precise); expected.push_back (precise);
            }
        single.processBlock (a, midi);
        beginReferenceRtProbe(); dual.processBlock (b, midi); const auto heap = endReferenceRtProbe();
        check (heap == 0, "double callback has no C++ heap operations");
        const auto& measuredSingle = single.*field (InterleaveTag {});
        const auto& measuredDouble = dual.*field (InterleaveTag {});
        check (single.hasLiveInput() && dual.hasLiveInput(), "both precisions observe real active input");
        for (int ch = 0; ch < channels; ++ch)
            for (int f = 0; f < 128; ++f)
            {
                const auto at = static_cast<size_t> (f * channels + ch);
                const auto sample = a.getSample (ch, f);
                check (std::memcmp (&measuredSingle[at], &sample, sizeof (float)) == 0
                    && std::memcmp (&measuredDouble[at], &sample, sizeof (float)) == 0,
                    "both precisions feed identical float measurement samples");
                check (std::memcmp (b.getReadPointer (ch) + f, &expected[static_cast<size_t> (ch * 128 + f)], sizeof (double)) == 0,
                       "normal double A preserves every input bit");
            }
        check (dual.getLatencySamples() == 0, "double A reports zero latency"); host.position += 128;
    }
    juce::AudioBuffer<float> silent (channels, 128); silent.clear();
    juce::AudioBuffer<double> tiny (channels, 128);
    const double tinyValue = std::ldexp (1.0, -160);
    for (int ch = 0; ch < channels; ++ch) for (int f = 0; f < 128; ++f) tiny.setSample (ch, f, tinyValue);
    single.processBlock (silent, midi); dual.processBlock (tiny, midi);
    check (single.hasLiveInput() && dual.hasLiveInput(), "both precisions retain the same active Watch rest");
    host.position = 0; // A new pass clears the prior active rest in the existing Watch contract.
    single.processBlock (silent, midi); dual.processBlock (tiny, midi);
    check (! single.hasLiveInput() && ! dual.hasLiveInput(), "a fresh silent pass is inactive in both precisions");
    for (int ch = 0; ch < channels; ++ch) for (int f = 0; f < 128; ++f)
        check (std::memcmp (tiny.getReadPointer (ch) + f, &tinyValue, sizeof (double)) == 0, "sub-float A still preserves double bits");
    juce::AudioBuffer<double> special (channels, 128);
    const std::uint64_t patterns[] {0, 0x8000000000000000ULL, 0x7ff8123456789abcULL};
    for (int ch = 0; ch < channels; ++ch) for (int f = 0; f < 128; ++f)
        std::memcpy (special.getWritePointer (ch) + f, &patterns[f % 3], sizeof (double));
    beginReferenceRtProbe(); dual.processBlock (special, midi);
    check (endReferenceRtProbe() == 0, "special double samples allocate no C++ heap");
    for (int ch = 0; ch < channels; ++ch) for (int f = 0; f < 128; ++f)
        check (std::memcmp (special.getReadPointer (ch) + f, &patterns[f % 3], sizeof (double)) == 0,
               "signed zero and NaN payload retain their original double bits");
    const auto fallback = [&] (int frames, bool missingScratch) {
        juce::AudioBuffer<double> audio (channels, frames);
        const double value = std::nextafter (0.125, 1.0);
        for (int ch = 0; ch < channels; ++ch) for (int f = 0; f < frames; ++f) audio.setSample (ch, f, value);
        // Deliberately exercise an unavailable prepared view; this is a white-box fault fixture.
        if (missingScratch) LiveTimingFixtureAccess::setPrecisionScratchFramesForTest (dual, 0);
        const auto before = dropped (dual);
        beginReferenceRtProbe(); dual.processBlock (audio, midi); const auto heap = endReferenceRtProbe();
        check (heap == 0 && dropped (dual) - before == static_cast<std::uint64_t> (frames * channels), "unprepared or oversized double view records the exact drop without RT allocation");
        for (int ch = 0; ch < channels; ++ch) for (int f = 0; f < frames; ++f)
            check (std::memcmp (audio.getReadPointer (ch) + f, &value, sizeof (double)) == 0, "fallback preserves A bits");
    };
    // Fast bounce/Freeze may deliver a larger native double offline block.
    // A f32 conversion may serve metering, but must not leak into the export.
    // This simulates flags/audio only, not a Sonar/Cakewalk callback trace.
    for (const int offlineFrames : { 2048, 65536 })
    {
        const double expected = std::nextafter (0.125, 1.0);
        juce::AudioBuffer<double> render (channels, offlineFrames);
        for (int ch = 0; ch < channels; ++ch)
            for (int f = 0; f < offlineFrames; ++f) render.setSample (ch, f, expected);
        dual.setNonRealtime (true);
        const auto before = dropped (dual);
        beginReferenceRtProbe(); dual.processBlock (render, midi); const auto heap = endReferenceRtProbe();
        check (heap == 0 && dropped (dual) == before, "native offline prepared block uses bounded precision scratch");
        check (! dual.hasFreshHostStopForMaximumPeak(), "offline processing never witnesses an ordinary Stop");
        for (int ch = 0; ch < channels; ++ch)
            for (int f = 0; f < offlineFrames; ++f)
                check (std::memcmp (render.getReadPointer(ch) + f, &expected, sizeof(double)) == 0,
                       "offline native 64-bit bounce never writes the float metering copy into the output");
        host.position += offlineFrames;
        dual.setNonRealtime (false);
    }
    fallback (262145, false); fallback (128, true);
    configure (dual, channels, host, true);
    check (! (dual.*field (ScratchTag {})).empty(), "reprepare allocates double scratch before callbacks");
    configure (dual, channels, host, false);
    // Ownership release is intentional: single precision must retain no allocated double workspace.
    check ((dual.*field (ScratchTag {})).capacity() == 0 && dual.*field (FramesTag {}) == 0, "single-precision reprepare releases double scratch");
    verifyDirectBypassedWithoutOwner<float> (single, channels);
    configure (dual, channels, host, true);
    verifyDirectBypassedWithoutOwner<double> (dual, channels);
    single.releaseResources(); dual.releaseResources();
}
// Direct AU-shell approximation; AudioComponent registration, plugin state
// serialization at the Apple wrapper, and real AU Reset are separate gates.
inline void verifyAuShellLifecycle (Processor::Role role, int channels)
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_AudioUnit);
    Processor processor (role);
    Host host;
    configure (processor, channels, host, true);
    check (processor.getTailLengthSeconds() == 0.0 && processor.getLatencySamples() == 0,
           "AU host contract is zero ordinary tail and latency");
    auto* bypass = processor.getBypassParameter();
    check (bypass != nullptr && bypass->getName (32) == "Bypass"
           && bypass->getDefaultValue() == 0.0f && bypass->getNumSteps() == 2,
           "same named two-state host BYPASS parameter for PRE and POST");
    processor.setUseShortTermLoudness (true);
    juce::MemoryBlock saved;
    processor.getStateInformation (saved);
    check (saved.getSize() > 0, "AU-shell state is serializable");
    processor.setUseShortTermLoudness (false);
    processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    juce::MemoryBlock replay;
    processor.getStateInformation (replay);
    const auto snapshot = juce::AudioProcessor::getXmlFromBinary (
        replay.getData(), static_cast<int> (replay.getSize()));
    check (snapshot != nullptr && snapshot->getStringAttribute ("loudness_view") == "S"
           && processor.useShortTermLoudness(),
           "saved shell display preference returns through native state methods");
    juce::MidiBuffer midi;
    constexpr double exact = 0.125;
    for (int frames : { 0, 1, 32, 128, 511, 1024, 4096 })
    {
        juce::AudioBuffer<double> block (channels, frames);
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < frames; ++i) block.setSample (ch, i, exact);
        processor.processBlock (block, midi);
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < frames; ++i)
                check (std::memcmp (block.getReadPointer (ch) + i, &exact, sizeof (double)) == 0,
                       "AU shell preserves each native A bit at variable slice sizes");
        host.position += frames;
    }
    processor.releaseResources();
    configure (processor, channels, host, true);
    check (! processor.hasFreshHostStopForMaximumPeak(),
           "release/reprepare must not masquerade as a fresh AU Stop");
    processor.releaseResources();
    processor.setPlayHead (nullptr);
}
template<typename Sample>
inline void verifyVst3ParameterFlush (Processor::Role role, int channels)
{
    juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
    auto owner = std::make_unique<Processor> (role);
    auto& processor = *owner;
    Host host;
    configure (processor, channels, host, sizeof (Sample) == sizeof (double));
    juce::MidiBuffer midi;
    juce::AudioBuffer<Sample> empty (channels, 0), valid (channels, 128);
    valid.clear();
    for (int c = 0; c < channels; ++c) valid.setSample (c, 0, Sample (0.125));
    const auto start = LiveTimingFixtureAccess::heartbeat (processor);
    for (int i = 0; i < 3; ++i)
    {
        beginReferenceRtProbe();
        processor.processBlock (empty, midi);
        const auto count = endReferenceRtProbe();
        check (count == 0, "zero-sample VST3 flush does not touch the heap");
    }
    check (LiveTimingFixtureAccess::heartbeat (processor) == start + 1,
           "empty real-time VST3 flush does not renew an old signal continuously");
    processor.processBlock (valid, midi);
    check (valid.getSample (0, 0) == Sample (0.125), "real frames at position zero are preserved");
    const auto next = LiveTimingFixtureAccess::heartbeat (processor);
    processor.processBlock (empty, midi);
    check (LiveTimingFixtureAccess::heartbeat (processor) == next + 1, "new audio resets empty flush cadence");
    auto* bypass = processor.getBypassParameter();
    check (bypass != nullptr, "ordinary VST3 bypass parameter is present");
    for (float v : { 0.0f, 1.0f })
    {
        bypass->setValue (v);
        juce::MemoryBlock saved;
        processor.getStateInformation (saved);
        bypass->setValue (1.0f - v);
        processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
        check (bypass->getValue() == v, "ordinary VST3 bypass survives saved state");
    }
    for (const char* value : { "", "2", "true" })
    {
        juce::XmlElement xml ("KirinHyphaState");
        if (*value) xml.setAttribute ("vst3_bypass", value);
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary (xml, old);
        bypass->setValue (1.0f);
        processor.setStateInformation (old.getData(), static_cast<int> (old.getSize()));
        check (bypass->getValue() == 1.0f, "missing or malformed project data preserves current bypass");
    }
    processor.releaseResources();
    processor.setPlayHead (nullptr);
}
// A host may apply a saved state after prepareToPlay, before the first non-empty callback.
template<typename Sample>
inline void verifyRestoredInput (Processor& processor, Host& host, int channels)
{
    configure (processor, channels, host, sizeof (Sample) == sizeof (double));
    const auto id = processor.instanceId();
    juce::MemoryBlock state;
    processor.getStateInformation (state);
    check (id.isNotEmpty() && addObsoleteRecordFields (state), "legacy state fixture");
    processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    check (! processor.isRecording() && processor.getLatencySamples() == 0, "restore must remain in Watch");
    juce::MemoryBlock nextState;
    processor.getStateInformation (nextState);
    const auto rewritten = juce::AudioProcessor::getXmlFromBinary (
        nextState.getData(), static_cast<int> (nextState.getSize()));
    check (rewritten && ! rewritten->hasAttribute ("keep") && ! rewritten->hasAttribute ("all_keep")
               && ! rewritten->hasAttribute ("record_keep"),
           "removed controls never return as saved state choices");

    juce::MidiBuffer midi;
    juce::AudioBuffer<Sample> empty (channels, 0), input (channels, 128), expected (channels, 128);
    for (int ch = 0; ch < channels; ++ch)
        for (int frame = 0; frame < 128; ++frame)
        {
            const Sample value = frame == 0 ? Sample (-0.0)
                : std::nextafter (Sample (ch * 128 + frame) / Sample (512), Sample (1));
            input.setSample (ch, frame, value);
            expected.setSample (ch, frame, value);
        }
    beginReferenceRtProbe();
    processor.processBlock (empty, midi);
    processor.processBlock (input, midi);
    const auto operations = endReferenceRtProbe();
    check (operations == 0, "restored callbacks must not touch the C++ heap");
    for (int ch = 0; ch < channels; ++ch)
        check (std::memcmp (input.getReadPointer (ch), expected.getReadPointer (ch), 128 * sizeof (Sample)) == 0,
               "the first block after restore must preserve native input bits");
    check (! processor.isRecording() && processor.getLatencySamples() == 0, "audio must not arm a restored session");
    juce::MemoryBlock replay;
    processor.getStateInformation (replay);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (replay.getData(), static_cast<int> (replay.getSize()));
    check (xml && omitsObsoleteRecordFields (*xml) && xml->getStringAttribute ("instance_id") == id,
           "restore preserves the instance and discards obsolete fields");
    processor.releaseResources();
    processor.setPlayHead (nullptr);
}

inline void verifyDoublePrecisionParity()
{
    beginReferenceRtProbe();
    auto* positive = ::operator new (64);
    static_cast<volatile char*> (positive)[0] = 1;
    const auto allocations = endReferenceRtProbe();
    beginReferenceRtProbe(); ::operator delete (positive);
    const auto frees = endReferenceRtProbe();
    check (allocations > 0 && frees > 0, "positive control observes actual C++ allocation and free");
    for (auto role : {Processor::Role::Pre, Processor::Role::Post})
        for (int channels : {1, 2})
        {
            verifyCase (role, channels);
            verifyAuShellLifecycle (role, channels);
            verifyVst3ParameterFlush<float> (role, channels);
            verifyVst3ParameterFlush<double> (role, channels);
            for (auto wrapper : { juce::AudioProcessor::wrapperType_AudioUnit,
                                  juce::AudioProcessor::wrapperType_VST3,
                                  juce::AudioProcessor::wrapperType_AAX })
            {
                Host host;
                juce::AudioProcessor::setTypeOfNextNewPlugin (wrapper);
                auto processor = std::make_unique<Processor> (role);
                verifyRestoredInput<float> (*processor, host, channels);
                verifyRestoredInput<double> (*processor, host, channels);
            }
        }
    std::cout << "double precision: PRE/POST, mono/stereo, measurement parity, bit identity, silence, drop, reprepare, RT heap PASS\n";
}
}
