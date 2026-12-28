#pragma once

#include "../src/HyphaSpectrumComponent.h"
#include <cstdlib>

// 線が途切れていないかは「線の無い図」との差で数える（Δ の図の PRE・POST は薄い線で、色そのものでは拾えない）。
namespace hypha::tests
{
inline juce::Image spectrumWithoutLines (const SpectrumComponent& like, KirinSpectrumView snapshot,
                                         presentation::Context context)
{
    for (auto& band : snapshot.pre_dbfs) band = -200.0f;
    for (auto& band : snapshot.post_dbfs) band = -200.0f;
    SpectrumComponent empty;
    empty.setPresentationContext (context);
    empty.setSignalActive (true);
    empty.setSize (like.getWidth(), like.getHeight());
    empty.setSnapshot (snapshot);
    juce::Image image (juce::Image::ARGB, like.getWidth(), like.getHeight(), true);
    juce::Graphics graphics (image);
    empty.paintEntireComponent (graphics, true);
    return image;
}

inline bool drawnColumn (const juce::Image& image, const juce::Image& empty, juce::Rectangle<int> probe, int x)
{
    for (int y = probe.getY(); y < probe.getBottom(); ++y)
    {
        const auto a = image.getPixelAt (x, y), b = empty.getPixelAt (x, y);
        if (std::abs (a.getRed() - b.getRed()) + std::abs (a.getGreen() - b.getGreen())
                + std::abs (a.getBlue() - b.getBlue()) > 12) return true;
    }
    return false;
}

inline int drawnColumns (const juce::Image& image, const juce::Image& empty, juce::Rectangle<int> probe)
{
    int count = 0;
    for (int x = probe.getX(); x < probe.getRight(); ++x) count += drawnColumn (image, empty, probe, x) ? 1 : 0;
    return count;
}

inline int drawnRuns (const juce::Image& image, const juce::Image& empty, juce::Rectangle<int> probe)
{
    int runs = 0;
    bool before = false;
    for (int x = probe.getX(); x < probe.getRight(); ++x)
    {
        const bool now = drawnColumn (image, empty, probe, x);
        runs += now && ! before ? 1 : 0;
        before = now;
    }
    return runs;
}
}
