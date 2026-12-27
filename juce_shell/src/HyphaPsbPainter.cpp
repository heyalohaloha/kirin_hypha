#include "HyphaDisplayDecimal.h"
#include "HyphaDisplayNumber.h"
#include "HyphaPsbPainter.h"
#include "HyphaStoppedHistory.h"
#include "HyphaDisplayDecimal.h"

#include "HyphaSpectrumGeometry.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"

#include <algorithm>
#include <cmath>

namespace hypha::psb_painter
{
namespace
{
float visualScale (juce::Rectangle<float> bounds) noexcept
{
    return spectrum_geometry::visualScaleFor (bounds);
}

float niceCeiling (const State& state) noexcept
{
    double peak = 0.0;
    for (const auto value : state.values)
        peak = std::max (peak, state.delta ? std::abs (value) : value);
    const double floor = state.delta ? 0.02 : 0.10;
    const double step = state.delta ? 0.01 : 0.05;
    return (float) std::min (1.0, std::max (floor, std::ceil (peak / step) * step));
}

juce::String valueText (double value, bool delta)
{
    if (! std::isfinite (value)) return juce::String::fromUTF8 (u8"—");
    const auto scaled = display_decimal::rounded (value * 100.0, 1);
    return (delta && scaled >= 0.0 ? "+" : "") + hypha::display_number::fixedAscii (scaled, 1)
         + (delta ? " PP" : "%");
}
}
juce::Rectangle<float> windowBounds (juce::Rectangle<float> bounds, presentation::Context presentation)
{
    const auto scale = visualScale (bounds);
    // The header remains on the quiet instrument face. Leave room below its last row for the
    // shared frame; the lower frame sits before the Bark labels, inside the existing bottom inset.
    return spectrum_geometry::plotBoundsFor (bounds)
        .withTrimmedTop (juce::jmax (32.0f, 30.0f * scale)
                         + (float) main_frame::insetFor (presentation))
        .withTrimmedBottom (14.0f * scale);
}

juce::Rectangle<float> dataBounds (juce::Rectangle<float> bounds, presentation::Context presentation)
{
    return windowBounds (bounds, presentation).reduced (1.0f);
}

int bandAt (juce::Rectangle<float> bounds, juce::Point<float> point,
            presentation::Context presentation) noexcept
{
    const auto plot = dataBounds (bounds, presentation);
    if (! plot.contains (point)) return -1;
    return juce::jlimit (0, (int) bandCount - 1,
        (int) ((point.x - plot.getX()) * (float) bandCount / plot.getWidth()));
}

void paintSubviewToggle (juce::Graphics& g, juce::Rectangle<float> bounds, bool psbSelected,
                         presentation::Context presentation)
{
    const auto scale = visualScale (bounds);
    const auto button = spectrum_geometry::subviewBoundsFor (
        spectrum_geometry::plotBoundsFor (bounds), scale);
    if (button.isEmpty())
        return; // 100% is view-only
    surface_material::paintControl (
        g, button, false, false, psbSelected, COL_LED_BLUE, 3.0f * scale);
    g.setFont (monoFont (presentation, typography::TextRole::action,
                         typography::Composition::visualization));
    g.setColour (psbSelected ? COL_LED_BLUE.brighter (0.24f)
                             : COL_TEXT_SECONDARY.withAlpha (0.92f));
    text_style::drawText (g, psbSelected ? "SPECTRUM" : "PSB", button.toNearestInt(),
                juce::Justification::centred);
}

void paint (juce::Graphics& g, juce::Rectangle<float> bounds, const State& state)
{
    const auto scale = visualScale (bounds);
    const auto outer = spectrum_geometry::plotBoundsFor (bounds);
    const auto window = windowBounds (bounds, state.presentation);
    const auto plot = dataBounds (bounds, state.presentation);
    surface_material::paintPanel (g, outer, 0.84f, 4.0f * scale);
    surface_material::paintObservationWell (g, window);

    g.setFont (monoFont (state.presentation, typography::TextRole::legend,
                         typography::Composition::visualization));
    g.setColour (COL_NORMAL.withAlpha (0.86f));
    text_style::drawText (g, state.delta ? "PSB / delta pp" : "PSB / POST %",
                juce::Rectangle<float> { outer.getX(), outer.getY(),
                    outer.getWidth() - 100.0f * scale, 18.0f * scale }.toNearestInt(),
                juce::Justification::centredLeft);
    if (! state.available && ! state.held)
    {
        g.setColour (COL_MUTED.withAlpha (0.72f));
        text_style::drawText (g, state.unavailableText, plot.toNearestInt(), juce::Justification::centred);
        return;
    }

    const auto ceiling = state.drawnCeiling > 0 ? static_cast<float> (state.drawnCeiling) : niceCeiling (state);
    const auto baseline = state.delta ? plot.getCentreY() : plot.getBottom();
    g.setColour (COL_MUTED.withAlpha (0.15f));
    for (int line = 0; line <= 4; ++line)
    {
        const auto y = plot.getY() + plot.getHeight() * (float) line / 4.0f;
        g.drawHorizontalLine ((int) std::round (y), plot.getX(), plot.getRight());
    }
    g.setColour (COL_NORMAL.withAlpha (0.32f));
    g.drawHorizontalLine ((int) std::round (baseline), plot.getX(), plot.getRight());

    if (state.held) g.beginTransparencyLayer (stopped_history::opacity);
    const auto slot = plot.getWidth() / (float) bandCount;
    const auto colour = state.delta ? COL_SPECTRUM_DELTA : COL_SPECTRUM_POST;
    for (std::size_t index = 0; index < bandCount; ++index)
    {
        const auto value = state.drawn ? (*state.drawn)[index] : state.values[index];
        const auto amount = (float) juce::jlimit (0.0, (double) ceiling, std::abs (value));
        const auto availableHeight = state.delta ? plot.getHeight() * 0.5f : plot.getHeight();
        const auto height = availableHeight * amount / ceiling;
        const auto x = plot.getX() + slot * (float) index;
        const auto y = state.delta && value >= 0.0 ? baseline - height
                     : state.delta ? baseline : baseline - height;
        auto bar = juce::Rectangle<float> (x + slot * 0.16f, y,
                                           slot * 0.68f, std::max (1.0f, height));
        const bool hovered = (int) index == state.hoverBand;
        g.setColour (colour.withAlpha (hovered ? 0.92f : 0.58f));
        g.fillRoundedRectangle (bar, std::min (2.0f * scale, bar.getWidth() * 0.25f));
    }

    if (state.held)
    {
        g.endTransparencyLayer();
        const auto note = state.hoverBand >= 0 ? plot.withTrimmedTop (18.0f * scale) : plot;
        stopped_history::paintNote (g, note, state.presentation, "LAST MEASUREMENT HELD", true);
    }
    g.setFont (monoFont (state.presentation, typography::TextRole::axis,
                         typography::Composition::visualization));
    g.setColour (COL_NORMAL.withAlpha (0.78f));
    const juce::Rectangle<float> axisLegend {
        outer.getX(), outer.getY() + 17.0f * scale,
        outer.getWidth(), 13.0f * scale
    };
    text_style::drawText (g, "0-24 Bark | LR", axisLegend.withTrimmedRight (90.0f * scale).toNearestInt(),
                juce::Justification::centredLeft);
    const auto limitText = display_number::fixed (ceiling * 100.0f, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
    text_style::drawText (g, state.delta ? "+/- " + limitText + " PP" : "0 - " + limitText + "%",
                axisLegend.toNearestInt(),
                juce::Justification::centredRight);
    for (const int band : { 1, 5, 10, 15, 20 })
    {
        const auto x = plot.getX() + slot * ((float) band - 0.5f);
        text_style::drawText (g, juce::String ((band - 0.5) * 1.2, 1), juce::Rectangle<float> (x - 12.0f * scale,
                    window.getBottom() + (float) main_frame::insetFor (state.presentation),
                    24.0f * scale, 14.0f * scale).toNearestInt(),
                    juce::Justification::centred);
    }
    if (state.hoverBand >= 0 && state.hoverBand < (int) bandCount)
    {
        const auto text = juce::String (state.hoverBand * 1.2, 1) + "-"
                        + juce::String ((state.hoverBand + 1) * 1.2, 1) + " Bark  "
                        + (state.held ? juce::String ("---") : valueText (state.values[(std::size_t) state.hoverBand], state.delta));
        auto readout = plot;
        readout = readout.removeFromTop (18.0f * scale).removeFromRight (juce::jmin (plot.getWidth(), 210.0f));
        g.setColour (BG.brighter (0.1f).withAlpha (0.96f));
        g.fillRoundedRectangle (readout, 3.0f * scale);
        g.setColour (COL_NORMAL);
        text_style::drawText (g, text, readout.toNearestInt(), juce::Justification::centred);
    }
}
}
