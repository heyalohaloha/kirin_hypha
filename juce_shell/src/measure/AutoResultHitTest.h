#pragma once
// Included once by AutoInventoryPainter.cpp: where a press or the pointer meets a
// result, in the same coordinates as the figure that is on screen.
namespace hypha::measure_face
{
std::optional<PointId> MeasurePresentation::terrainHoverPoint (const MeasureLayout& layout) const
{
    if (! terrainHover || ! layout.drawsTerrain() || ! layout.main.toFloat().contains (*terrainHover)) return {};
    return hitTestResult (*terrainHover, layout);
}
void MeasurePresentation::paintTerrainHover (juce::Graphics& g, const MeasureLayout& layout) const
{
    const auto id = terrainHoverPoint (layout);
    if (! id || *id == signal.selection.origin) return;
    if (response_hero::applies (automatic))
    {
        const auto figure = response_hero::figure (automatic);
        const auto plane = response_hero::plane (layout, figure);
        for (const auto& tone : figure.tones)
            if (tone.origin == *id)
            {
                g.setColour (plot::gold.withAlpha (0.8f));
                g.drawEllipse (juce::Rectangle<float> (13.f, 13.f).withCentre (plane.at (tone.hz, tone.db)), 1.2f);
            }
    }
    else
        plot::terrainMark (g, automatic, plot::Terrain (layout.chart, automatic), *id, false);
}
std::optional<PointId> MeasurePresentation::hitTestResult (Dot pos, const MeasureLayout& layout) const
{
    if (! layout.drawsInventory()) return {};
    if (layout.rail.toFloat().contains (pos))
    {
        const auto first = juce::jmax (0, page) * layout.pageSize();
        const auto count = juce::jmin (layout.pageSize(), int (automatic.rows.size()) - first);
        for (int i = 0; i < count; ++i)
            if (layout.row (i, count).toFloat().contains (pos))
            {
                const auto& entry = automatic.rows[std::size_t (first + i)];
                if (entry.reading.isNotEmpty() && automatic.lookup (entry.origin)) return entry.origin;
                return {};
            }
    }
    if (! layout.drawsTerrain() || ! layout.main.toFloat().contains (pos)) return {};
    if (response_hero::applies (automatic))
    {
        const auto figure = response_hero::figure (automatic);
        const auto tone = response_hero::hit (response_hero::plane (layout, figure), figure, pos);
        return tone && automatic.lookup (*tone) ? tone : std::nullopt;
    }
    const plot::Terrain plane (layout.chart, automatic);
    float best = 4.0f;
    std::optional<PointId> hit;
    for (const auto& p : automatic.points)
    {
        if (! plot::Terrain::visible (p, automatic)) continue;
        const auto d = plane.project (p).getDistanceFrom (pos);
        if (d < best)
        {
            best = d;
            hit = p.selection.origin;
        }
        else if (std::abs (d - best) < 0.001f) hit.reset();
    }
    return hit && automatic.lookup (*hit) ? hit : std::nullopt;
}
}
