#pragma once
#include "../src/HyphaSpectrumCornerKey.h"
#include "../src/HyphaSpectrumFrameCadence.h"
#include "../src/HyphaSpectrumGlowLayers.h"
#include "../src/HyphaSpectrumPainter.h"
#include "../src/HyphaSpectrumComponent.h"
#include "../src/HyphaSpectrumGeometry.h"
#include "SpectrumPerformanceFixture.h"
#include <limits>
#include <stdexcept>

namespace hypha::tests
{
inline void verifySpectrumProductCadence()
{
    const auto check = [] (bool ok, const char* what)
    { if (! ok) throw std::runtime_error (what); };
    using spectrum_display::FrameCadence;
    FrameCadence cadence;
    constexpr auto interval = FrameCadence::intervalMs;
    static_assert (interval == 1000.0 / 30.0);
    check (cadence.due (0), "first spectrum presentation is immediate");
    check (! cadence.due (interval - 0.001), "no spectrum frame before one interval");
    check (cadence.due (interval), "spectrum frame at one interval");
    check (! cadence.due (interval), "no duplicate frame at one timestamp");
    check (cadence.due (2 * interval), "next spectrum frame at two intervals");
    check (cadence.due (10'125), "stalled presentation resumes once");
    check (! cadence.due (10'125) && ! cadence.due (304 * interval - 0.001), "no catch-up burst");
    check (cadence.due (304 * interval), "deadline phase survives stall");
    check (cadence.due (5) && ! cadence.due (5 + interval - 0.001), "clock rewind restarts cadence");
    cadence.reset();
    check (cadence.due (6), "hide or disable reset permits immediate show");
    check (! cadence.due (std::numeric_limits<double>::quiet_NaN()), "invalid clock rejected");
    check (! cadence.due (std::numeric_limits<double>::infinity()), "infinite clock rejected");
    check (! cadence.due (-1) && cadence.due (7), "negative clock resets safely");
    for (const int displayHz : { 60, 120, 144 })
    {
        FrameCadence display;
        int ticks = 0;
        for (int frame = 0; frame <= displayHz * 10; ++frame)
            ticks += display.due (1'000.0 * frame / displayHz) ? 1 : 0;
        check (ticks == 301, "ten seconds has 300 intervals plus first frame at every display rate");
    }
}

inline void verifySpectrumProductGlowLayers()
{
    const auto check = [] (bool ok, const char* what)
    { if (! ok) throw std::runtime_error (what); };
    using namespace spectrum_painter;
    static_assert (glowLayers.size() == 3 && glowLayers[0] == 0
                   && glowLayers[1] == 2 && glowLayers[2] == 5);
    SpectrumBins pre {}, post {}, delta {};
    SpectrumValidity valid {};
    pre.fill (-30); post.fill (-24); delta.fill (6); valid.fill (1);
    PathWorkspace paths;
    juce::Image image (juce::Image::ARGB, 600, 300, true);
    juce::Graphics graphics (image);
    paintCurves (graphics, { 10, 10, 580, 280 }, 1.0f,
                 pre, post, delta, valid, nullptr, nullptr, 96, 1, false, &paths);
    int populated = 0;
    for (size_t layer = 0; layer < PathWorkspace::layers; ++layer)
    {
        bool hasRibbon = false;
        for (size_t bucket = 1; bucket < PathWorkspace::levels; ++bucket)
            hasRibbon = hasRibbon || ! paths.existing (
                PathWorkspace::tipBase + layer * PathWorkspace::levels + bucket).isEmpty();
        const bool selected = layer == 0 || layer == 2 || layer == 5;
        check (hasRibbon == selected, "only original glow layers zero, two, five are generated");
        populated += hasRibbon ? 1 : 0;
    }
    check (populated == 3, "three glow ribbons remain");
    valid.fill (0);
    paintCurves (graphics, { 10, 10, 580, 280 }, 1.0f,
                 pre, post, delta, valid, nullptr, nullptr, 96, 1, false, &paths);
    for (size_t slot = PathWorkspace::tipBase; slot < PathWorkspace::highlightBase; ++slot)
        check (paths.existing (slot).isEmpty(), "invalid delta clears retained glow ribbons");
}

inline void verifySpectrumImmediateInteraction()
{
    const auto check = [] (bool ok, const char* what)
    { if (! ok) throw std::runtime_error (what); };
    SpectrumComponent view;
    view.setSize (576, 280);
    view.setSignalActive (true);
    view.setAnimationVisible (false); // No presentation tick can supply an accidental repaint.
    view.setSnapshot (spectrumPerformanceFixture());
    const auto event = [&view] (juce::Point<float> position)
    {
        return juce::MouseEvent {
            juce::Desktop::getInstance().getMainMouseSource(), position, {}, 0, 0, 0, 0, 0,
            &view, &view, {}, position, {}, 0, false };
    };
    const auto bounds = view.getLocalBounds().toFloat();
    const auto scale = spectrum_geometry::visualScaleFor (bounds);
    const auto outer = spectrum_geometry::plotBoundsFor (bounds);
    auto before = view.interactionRepaintsForTest();
    view.mouseDown (event (spectrum_geometry::markBoundsFor (outer, scale).getCentre()));
    check (view.hasMark() && view.interactionRepaintsForTest() > before,
           "MARK changes state and requests repaint before next frame");
    const auto plot = spectrum_geometry::dataPlotBoundsFor (bounds, false);
    const auto pointer = plot.getCentre();
    before = view.interactionRepaintsForTest();
    const auto lastCurve = view.curveUpdateTimeForTest();
    view.mouseMove (event (pointer));
    check (view.interactionRepaintsForTest() > before, "hover requests immediate repaint");
    before = view.interactionRepaintsForTest();
    view.mouseMove (event (pointer));
    check (view.interactionRepaintsForTest() == before, "unchanged hover does not request another repaint");
    view.mouseExit (event (pointer));
    check (view.interactionRepaintsForTest() > before, "hover exit requests immediate repaint");
    before = view.interactionRepaintsForTest();
    view.mouseDown (event (pointer));
    check (view.focusLockFrequencyHz() > 0 && view.interactionRepaintsForTest() > before,
           "plot click locks focus and requests immediate repaint");
    check (view.curveUpdateTimeForTest() == lastCurve, "interaction does not force a model tick");
    const auto readout = spectrum_geometry::readoutBoundsFor (outer, scale, scale > 1.1f, true);
    // 固定した値の帯は、POST だけの図では一番上の行（単位・線の名・0 dBFS）の下に、差の図では中央の 0 dB の線より上に出る。
    for (const auto box : { juce::Rectangle<float> { 584.0f, 270.0f }, juce::Rectangle<float> { 884.0f, 460.0f } })
    {
        const auto boxScale = spectrum_geometry::visualScaleFor (box);
        const auto boxPlot = spectrum_geometry::plotBoundsFor (box);
        check (spectrum_geometry::readoutBoundsFor (boxPlot, boxScale, true, true, true).getY()
                   >= spectrum_geometry::dataPlotBoundsFor (box, true, 96.0f, true).getY() + spectrum_geometry::plotLegendRow,
               "the POST reading band leaves the legend and 0 dBFS row readable");
        check (spectrum_geometry::readoutBoundsFor (boxPlot, boxScale, true, true, false).getBottom() + 6.0f
                   <= spectrum_geometry::dataPlotBoundsFor (box, true, 96.0f, false).getCentreY(),
               "the difference band stays clear of the 0 dB line");
    }
    // 凡例の下地：200% 以上では、明るい線の上に描いても字の周りは暗くなる。小さい窓では敷かず、線を隠さない。
    for (const int width : { 450, 600, 900 })
    {
        juce::Image key (juce::Image::ARGB, 320, 40, true);
        {
            juce::Graphics g (key);
            g.fillAll (juce::Colours::white);
            spectrum_corner_key::paint (g, key.getBounds().toFloat(), false, true, presentation::forEditor (width, width * 2 / 3));
        }
        if (width >= 600)
            for (const int x : { 4, 8, 40, 60 })
                check (key.getPixelAt (x, 4).getBrightness() < 0.3f, "legend backing keeps curves off the words");
        else
            check (key.getPixelAt (4, 4).getBrightness() > 0.9f, "a small window keeps the curve under the legend");
    }
    before = view.interactionRepaintsForTest();
    view.mouseDown (event (spectrum_geometry::focusClearBoundsFor (readout, scale).getCentre()));
    check (view.focusLockFrequencyHz() <= 0 && view.interactionRepaintsForTest() > before,
           "clearing LOCK requests immediate repaint");
    before = view.interactionRepaintsForTest();
    view.setSize (577, 281);
    check (view.interactionRepaintsForTest() > before, "resize requests immediate repaint");
}
}
