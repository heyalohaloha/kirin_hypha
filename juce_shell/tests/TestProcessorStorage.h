#pragma once
#include "../src/PluginProcessor.h"
#include <atomic>
#include <stdexcept>
#if JUCE_WINDOWS
 #include <process.h>
#else
 #include <unistd.h>
#endif

namespace hypha::tests
{
// Native fixtures own their opaque instance IDs. Seed only an empty persist field before
// prepare; retain restored/explicit IDs and the real project/session resolution and timers.
// No test hook or alternate identity generation is compiled into the shipping processor.
struct FixtureInstanceField
{
    using Type = juce::String KirinHyphaProcessorBase::*;
    friend Type fixtureInstanceField (FixtureInstanceField);
};
template <class Tag, typename Tag::Type Member> struct FixtureFieldAccess
{
    friend typename Tag::Type fixtureInstanceField (Tag) { return Member; }
};
template struct FixtureFieldAccess<FixtureInstanceField, &KirinHyphaProcessorBase::persistInstanceId>;
struct FixtureReadyField
{
    using Type = std::atomic<bool> KirinHyphaProcessorBase::*;
    friend Type fixtureInstanceField (FixtureReadyField);
};
template struct FixtureFieldAccess<FixtureReadyField, &KirinHyphaProcessorBase::writesEnabled>;

inline bool fixtureStorageReady (const KirinHyphaProcessorBase& processor)
{
    // Supplying an ID must not make an asynchronous product fixture look ready early.
    return (processor.*fixtureInstanceField (FixtureReadyField {})).load (std::memory_order_acquire);
}


inline void prepareFixtureProcessor (KirinHyphaProcessorBase& processor, double rate, int frames)
{
    auto& id = processor.*fixtureInstanceField (FixtureInstanceField {});
    if (id.isEmpty())
    {
        static std::atomic<unsigned> next { 1 };
        const auto value = next.fetch_add (1);
        if (value > 0xffff) throw std::runtime_error ("fixture instance ID budget exhausted");
        // Test programs run side by side on one storage root; the same ID in a second live
        // program is a held copy, so its PRE never publishes. Keep each program's IDs apart.
       #if JUCE_WINDOWS
        const auto program = static_cast<int> (_getpid());
       #else
        const auto program = static_cast<int> (::getpid());
       #endif
        id = "i" + juce::String::toHexString (program) + "x" + juce::String::toHexString (value);
    }
    processor.prepareToPlay (rate, frames);
}

// Both the cold project load and the prepared processor must ignore this legacy payload.
inline bool addObsoleteRecordFields (juce::MemoryBlock& state)
{
    const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    if (! xml || ! xml->hasTagName ("KirinHyphaState")) return false;
    xml->setAttribute ("keep_phase", 2);
    xml->setAttribute ("all_keep", true);
    xml->createNewChildElement ("Keep")->setAttribute ("recording", true);
    juce::AudioProcessor::copyXmlToBinary (*xml, state);
    return true;
}

inline bool omitsObsoleteRecordFields (const juce::XmlElement& xml)
{
    return xml.hasTagName ("KirinHyphaState") && ! xml.hasAttribute ("keep_phase")
        && ! xml.hasAttribute ("all_keep") && xml.getChildByName ("Keep") == nullptr;
}
}
