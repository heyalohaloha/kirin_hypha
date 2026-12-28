#pragma once
// Included by AutoTerrainPainter inside plot, where the existing text style,
// font, marker coordinates and reserved chart box are already available.
#include "../HyphaDisplayDecimal.h"
#include "AutoFaceText.h"
inline void largestTerrainChange(juce::Graphics& g, const presentation::Context& c,
                                 const Terrain& plane, const ObservedPoint& peak, Box chart)
{
    const auto p = plane.project(peak);
    if (!std::isfinite(p.x) || !std::isfinite(p.y)) return;
    const auto font = labelFont(labelFont(c, typography::TextRole::readout,
                                         typography::Composition::visualization), float (12 + faceUp(c)));
    const auto shown = display_decimal::rounded (peak.delta, 1) + 0.0;
    const juce::String sign = shown > 0. ? "+" : "";
    const auto value = sign + number(shown) + " dB";
    const auto text = i18n::tr("Max change on map") + " " + value;
    const auto width = int(std::ceil(text_style::shownWidth(font, displaySigns(text)))) + 6;
    const auto labelBox = chart.reduced(2);
    const auto tag = auto_terrain_change::place(labelBox.getX(), labelBox.getY(), labelBox.getRight(),
        labelBox.getBottom(), int(std::lround(p.x)), int(std::lround(p.y)), width, 16 + faceUp(c));
    if (!tag.good) return;
    const Box rect {tag.x, tag.y, width, 16 + faceUp(c)};
    g.setColour(paper.withAlpha(0.94f));
    g.fillRoundedRectangle(rect.toFloat(), 2.f);
    g.setColour(gold);
    g.drawEllipse(p.x - 3.f, p.y - 3.f, 6.f, 6.f, 1.f);
    faceLabel(g, c, text, rect.reduced(2, 0), gold, 12.f);
}
