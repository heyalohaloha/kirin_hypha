#pragma once
#include "../src/HyphaIvoryVu.h"
#include "../src/HyphaKeptArt.h"
#include "../src/HyphaModuleOwned.h"
#include "../src/HyphaTextStyle.h"

#include <cstdio>
#include <cstdlib>

// A host detaches the DLL after JUCE has shut down. Nothing that holds a graphics object may be left
// for that moment: declared before the JUCE initialiser, this looks once it has gone.
namespace hypha::tests
{
struct KeptArtEmptyAfterJuce
{
    ~KeptArtEmptyAfterJuce()
    {
        requireReleased ("after the last instance");
        {
            // The host inserts Hypha again in the same process: the art is made anew, then goes again.
            const juce::ScopedJuceInitialiser_GUI again;
            const auto remade = hybrid_vu::ivory::grainTexture();
            if (! remade.isValid() || remade.getPixelData() == witness.get() || kept_art::Store::size() == 0u)
                stop ("art was not made again", kept_art::Store::size());
            witness = remade.getPixelData();
        }
        requireReleased ("after a second insertion");
        witness = nullptr;
    }

    inline static juce::ImagePixelData::Ptr witness;

private:
    static void requireReleased (const char* when)
    {
        const auto left = kept_art::Store::size();
        const bool pixelsHeld = witness != nullptr && witness->getReferenceCount() != 1;
        if (left != 0u || pixelsHeld) stop (when, left);
    }

    static void stop (const char* when, size_t left)
    {
        std::fprintf (stderr, "Kept art outlives JUCE: %s, %zu objects\n", when, left);
        std::_Exit (1);
    }
};

inline bool keptArtSharesAndReleases()
{
    const auto first = hybrid_vu::ivory::grainTexture();
    const auto kept = kept_art::Store::size();
    const auto second = hybrid_vu::ivory::grainTexture();
    if (kept == 0u || kept_art::Store::size() != kept || first.getPixelData() != second.getPixelData()) return false;
    // The witness alone may still hold the pixels once JUCE has emptied the store.
    KeptArtEmptyAfterJuce::witness = first.getPixelData();
    const juce::Font font (14.0f);
    const auto tall = text_style::wrappedHeight ("one two three four five six", font, 60);
    return tall > 0.0f && text_style::wrappedHeight ("one two three four five six", font, 60) == tall;
}

// Outside a process that is ending, a module-lifetime owner destroys what it holds.
inline bool moduleOwnedEndsWithItsModule()
{
    static int ended = 0;
    struct Probe { int value = 7; ~Probe() { ++ended; } };
    {
        const ModuleOwned<Probe> owned;
        if ((*owned).value != 7 || ended != 0 || processIsEnding()) return false;
    }
    return ended == 1;
}

inline bool verifyModuleLifetime() { return moduleOwnedEndsWithItsModule() && keptArtSharesAndReleases(); }

// JUCE for a whole test run. Members go in reverse, so the check looks once JUCE has gone.
struct JuceThenNoKeptArt
{
    KeptArtEmptyAfterJuce afterJuce;
    juce::ScopedJuceInitialiser_GUI initialiser;
};
}
