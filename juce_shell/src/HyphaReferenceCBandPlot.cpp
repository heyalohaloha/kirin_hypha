#include "HyphaReferenceCBandPlot.h"
#include "HyphaDisplayNumber.h"
#include "HyphaReferenceComponent.h"
#include "HyphaReferenceCueSummary.h"
#include "HyphaReferenceHelp.h"
#include "HyphaReferenceHelpText.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"
#include <cmath>

namespace hypha::reference_ui::c_band_plot
{
float logX (double frequency, double minimum, double maximum,
            juce::Rectangle<float> area)
{
    if (minimum <= 0.0 || maximum <= minimum || frequency <= 0.0)
        return area.getX();
    const auto normalized = std::log (juce::jlimit (minimum, maximum, frequency) / minimum)
                          / std::log (maximum / minimum);
    return area.getX() + static_cast<float> (normalized) * area.getWidth();
}

void paintInsideCBands (juce::Graphics& g, juce::Rectangle<float> row, const State& state,
                        presentation::Context context)
{
    const auto gain = chartGainDb (state);
    if (! cueComparisonWindowReady (state) || ! std::isfinite (gain)) return;
    const auto font = labelFont (context, typography::TextRole::readout, typography::Composition::information);
    if (font.getHeight() < 12.0f) return;
    const bool matched = state.comparisonMode != "original";
    const auto heading = matched ? i18n::tr ("Band level difference  A - C (dB, level-matched)")
                                 : i18n::tr ("Band level difference  A - C (dB, original level)");
    static constexpr const char* shortNames[] { "LOW", "L-M", "MID", "HI" };
    static constexpr const char* wideNames[] { "LOW", "LOW-MID", "MID", "HIGH" };
    constexpr double edges[] { 20.0, 250.0, 2000.0, 8000.0, 20000.0 };
    const auto x = [&row] (double hz) { return logX (hz, 20.0, 20000.0, row); };
    g.setFont (minimumLabelFont (font, font.getHeight())); g.setColour (COL_NORMAL);
    const auto paintChip = [&] (const juce::String& text, juce::Rectangle<float> cell, juce::Justification alignment)
    {
        const auto width = text_style::shownWidth (font, text) + 6.0f;
        if (width > cell.getWidth()) return;
        auto chip = alignment == juce::Justification::centredLeft
            ? cell.withWidth (width) : cell.withSizeKeepingCentre (width, cell.getHeight());
        g.setColour (juce::Colour (0xff171615u));
        g.fillRoundedRectangle (chip, 2.0f);
        g.setColour (COL_NORMAL);
        text_style::drawText (g, text, chip.reduced (3.0f, 0.0f), alignment, false);
    };
    paintChip (heading, row.translated (0.0f, -row.getHeight()), juce::Justification::centredLeft);
    for (size_t n = 0; n < 4; ++n)
    {
        const auto a = state.aKirin->balanceDb[n], c = state.cueKirin->balanceDb[n];
        const auto delta = a - c - gain;
        if (! std::isfinite (delta) || a <= -200.0 || c <= -200.0) continue;
        const auto shown = std::abs (delta) < 0.05 ? 0.0 : delta;
        const auto number = (shown >= 0.0 ? "+" : "") + display_number::withMinus (hypha::display_number::fixedAscii (shown, 1));
        const auto cell = row.withX (x (edges[n])).withRight (x (edges[n + 1]));
        const auto wide = juce::String (wideNames[n]) + " " + number;
        const bool fitsWide = context.logicalWidth >= 900 && text_style::shownWidth (font, wide) + 6.0f <= cell.getWidth();
        paintChip (fitsWide ? wide : juce::String (shortNames[n]) + " " + number, cell, juce::Justification::centred);
        if (n != 0)
        {
            g.setColour (COL_NORMAL.withAlpha (0.42f));
            g.drawVerticalLine (juce::roundToInt (x (edges[n])), row.getY() + 3.0f, row.getBottom() - 3.0f);
            g.setColour (COL_NORMAL);
        }
    }
    help::note (row.toNearestInt(), state.song.shown ? help_text::songBands : help_text::cueBands);
}
}
