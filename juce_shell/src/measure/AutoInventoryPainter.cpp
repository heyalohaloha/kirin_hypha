#include "MeasureLayout.h"
namespace hypha::measure_face
{
namespace plot
{
juce::String stageLabel (SessionStage s)
{
    switch (s)
    {
        case SessionStage::idle:       return "AUTO";
        case SessionStage::preparing:  return "CHECK";
        case SessionStage::measuring:  return "MEASURING";
        case SessionStage::refining:   return "REFINING";
        case SessionStage::history:    return "HISTORY";
        case SessionStage::complete:   return "AUTO RESULTS";
        case SessionStage::stopped:    return "STOPPED";
        case SessionStage::failed:     return "STOPPED";
    }
    return {};
}
juce::String inventoryLabel (const juce::String& name)
{
    if (i18n::current() == i18n::Language::japanese)
    {
        const char* jp[] = { u8"遅延", u8"振幅", u8"ダイナミクス", u8"歪み", u8"ステレオ", u8"ラウドネス" };
        for (int i = 0; i < 6; ++i)
            if (name == MeasureLayout::inventoryTitle (i)) return juce::String::fromUTF8 (jp[i]);
    }
    return name;
}
void card (juce::Graphics& g, const presentation::Context& c, Box area,
           const juce::String& name, const juce::String& reading,
           const std::vector<float>& trend = {})
{
    g.setColour (juce::Colour { 0xff211b13 });
    g.fillRoundedRectangle (area.toFloat(), 4);
    g.setColour (grid);
    g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 4, 1);
    auto r = area.reduced (7, 3);
    label (g, c, name, r.removeFromTop (17), muted, 12.5f);
    label (g, c, reading, r.removeFromTop (21), gold, 17.5f);
    if (trend.size() < 2 || r.getHeight() < 6) return;
    const auto range = std::minmax_element (trend.begin(), trend.end());
    const auto span = *range.second - *range.first;
    if (! std::isfinite (span) || span <= 0) return;
    juce::Path shape;
    bool fresh = true;
    for (std::size_t i = 0; i < trend.size(); ++i)
    {
        if (! std::isfinite (trend[i])) { fresh = true; continue; }
        const Dot pt { float (r.getX()) + float (r.getWidth()) * float (i) / float (trend.size() - 1),
                       float (r.getBottom()) - float (r.getHeight()) * (trend[i] - *range.first) / span };
        if (fresh) shape.startNewSubPath (pt);
        else shape.lineTo (pt);
        fresh = false;
    }
    g.setColour (gold);
    g.strokePath (shape, juce::PathStrokeType (1.2f));
}
}
void paintAuto (juce::Graphics& g, const presentation::Context& c, const MeasurePresentation& view,
                const MeasureLayout& layout)
{
    using namespace plot;
    const auto& a = view.automatic;
    auto top = layout.header;
    label (g, c, juce::String::fromUTF8 (u8"LEVEL × FREQ"), top.removeFromLeft (136), gold, 16);
    const auto progress = a.decided > 0
        ? juce::String (a.measured) + " / " + juce::String (a.decided)
          + (a.extra > 0 ? "    +" + juce::String (a.extra) : juce::String()) : juce::String();
    label (g, c, stageLabel (a.stage), top.removeFromRight (layout.rail.getWidth()), gold, 14);
    label (g, c, progress, top.removeFromRight (172).reduced (12, 0), cyan, 14, juce::Justification::centredRight);
    const auto path = view.pathState.isEmpty() ? i18n::tr ("DAW: UNKNOWN / PRE: UNKNOWN") : view.pathState;
    label (g, c, view.active() && a.status.isNotEmpty() ? localStatus (a.status) : path,
           top, muted, 14, juce::Justification::centred);
    if (layout.chart.getWidth() < 150 || layout.chart.getHeight() < 52) return;
    surface (g, layout.main);
    terrain (g, c, a, layout.chart);
    const auto first = juce::jmax (0, view.page) * layout.pageSize();
    const auto count = juce::jmin (layout.pageSize(), int (a.rows.size()) - first);
    if (count <= 0)
    {
        for (int i = 0; i < juce::jmin (6, layout.pageSize()); ++i)
            card (g, c, layout.row (i, juce::jmin (6, layout.pageSize())), inventoryLabel (MeasureLayout::inventoryTitle (i)), juce::String::fromUTF8 (u8"—"));
    }
    for (int i = 0; i < count; ++i)
    {
        const auto& entry = a.rows[std::size_t (first + i)];
        const auto* measured = a.lookup (entry.origin);
        const auto box = layout.row (i, count);
        if (measured != nullptr)
            card (g, c, box, inventoryLabel (entry.title) + (entry.state.isEmpty() ? juce::String() : "   " + entry.state),
                  entry.reading, entry.trend);
        else card (g, c, box, inventoryLabel (entry.title), juce::String::fromUTF8 (u8"—  ") + entry.state);
    }
}
}
