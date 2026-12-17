#include "MeasureLayout.h"
#include <limits>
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
juce::String missingLabel (const AutoSnapshot& a, bool compact)
{
    if (a.stage != SessionStage::complete || ! a.status.startsWith ("PARTIAL ")) return {};
    const auto n = a.status.substring (8).upToFirstOccurrenceOf (" ", false, false);
    if (n.isEmpty() || ! n.containsOnly ("0123456789") || ! n.containsAnyOf ("123456789")) return {};
    const bool jp = i18n::current() == i18n::Language::japanese;
    auto text = (jp ? juce::String::fromUTF8 (u8"欠測 ") : juce::String (compact ? "GAPS " : "MISSING ")) + n;
    if (a.status.contains ("CPU STATE UNKNOWN"))
    {
        text += jp ? juce::String::fromUTF8 (compact ? u8"  CPU不明" : u8"   CPU 状態不明") : "  CPU UNKNOWN";
        const auto reason = a.status.fromFirstOccurrenceOf ("CPU STATE UNKNOWN ", false, false)
                                    .upToFirstOccurrenceOf (" ", false, false);
        if (compact) return text;
        if (reason == "OFFLINE") text += jp ? juce::String::fromUTF8 (u8"  非実時間") : "  OFFLINE";
        else if (reason == "THREAD") text += jp ? juce::String::fromUTF8 (u8"  別スレッド") : "  THREAD";
        else if (reason == "LOOKAHEAD") text += jp ? juce::String::fromUTF8 (u8"  先読み疑い") : "  LOOKAHEAD";
        else if (reason == "COUNT") text += jp ? juce::String::fromUTF8 (u8"  数不足") : "  COUNT";
        else if (reason == "BLOCK") text += "  " + i18n::tr ("Block mismatch");
    }
    else if (a.status.contains ("HW UNCALIBRATED"))
        text += jp ? juce::String::fromUTF8 (u8"   未校正") : "   UNCALIBRATED";
    else if (a.status.contains ("BELOW PRE OR VARYING"))
        text += jp ? juce::String::fromUTF8 (u8"   PRE 以下／変動") : "   BELOW PRE OR VARYING";
    else if (a.status.contains ("IMD") || a.status.contains ("ALIAS"))
        text += jp ? juce::String::fromUTF8 (u8"   対照未確認") : "   UNCERTAIN";
    return text;
}
void card (juce::Graphics& g, const presentation::Context& c, Box area,
           const juce::String& name, const juce::String& reading,
           const std::vector<float>& trend = {}, bool hasFloorBound = false,
           const juce::String& state = {}, const juce::String& detail = {})
{
    const auto box = area.toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff241e16), box.getTopLeft(),
                                            juce::Colour (0xff15120f), box.getBottomRight(), false));
    g.fillRoundedRectangle (box, 4);
    g.setColour (grid);
    g.drawRoundedRectangle (box.reduced (0.5f), 4, 1);
    const bool threeLines = state.isNotEmpty() || detail.isNotEmpty();
    auto r = area.reduced (7, threeLines ? 2 : 3);
    const bool graph = trend.size() >= 2 && r.getHeight() >= (threeLines ? 48 : 42);
    const auto valueLabel = [&] (const juce::String& value, Box slot, float preferred)
    {
        // Keep units visible on the compact rail, with the same 12 px floor as label().
        const auto font = labelFont (c, typography::TextRole::readout, typography::Composition::visualization);
        const auto shown = displaySigns (value);
        while (preferred > 12.f && text_style::shownWidth (labelFont (font, preferred), shown) > float (slot.getWidth()))
            preferred = juce::jmax (12.f, preferred - .5f);
        label (g, c, value, slot, gold, preferred);
    };
    const auto limit = juce::String::fromUTF8 (u8"   ≤");
    const bool titled = name.startsWith ("THD ") && name.contains (limit) && name.endsWith ("Hz");
    const bool gridThd = reading.startsWith ("THD ") && reading.contains (" / ") && reading.endsWith (" kHz");
    const bool toneThd = reading.startsWith ("THD ") && reading.contains (" 20 Hz - ") && reading.endsWith (" kHz");
    if (detail.isNotEmpty())
    {
        const auto font = labelFont (labelFont (c, typography::TextRole::readout, typography::Composition::visualization), 12.f);
        const auto heading = state.isEmpty() || text_style::shownWidth (font, name + "  " + state) > float (r.getWidth())
                           ? name : name + "  " + state;
        label (g, c, heading, r.removeFromTop (12), muted, 12);
        valueLabel (reading.replace (" ... ", juce::String::fromUTF8 (u8"…")), r.removeFromTop (15), 15);
        label (g, c, detail, r.removeFromTop (12), muted, 12);
    }
    else if (! hasFloorBound && (titled || gridThd || toneThd))
    {
        const auto divider = gridThd ? " / " : " 20 Hz - ";
        auto title = titled ? name.upToFirstOccurrenceOf (limit, false, false) : name;
        auto value = titled ? reading : reading.upToFirstOccurrenceOf (divider, false, false);
        const auto upper = titled ? name.fromFirstOccurrenceOf (limit, false, false)
                                  : reading.fromFirstOccurrenceOf (divider, false, false);
        if (! titled && value.startsWith ("THD "))
        {
            title = juce::String ("THD") + title.fromFirstOccurrenceOf ("   ", true, false);
            value = value.substring (4);
        }
        label (g, c, title, r.removeFromTop (12), muted, 12.f);
        valueLabel (value.replace (" ... ", juce::String::fromUTF8 (u8"…")), r.removeFromTop (15), value.contains (" ... ") ? 12.f : 15.f);
        const auto prefix = toneThd ? juce::String::fromUTF8 (u8"20 Hz – ") : juce::String::fromUTF8 (u8"≤ ");
        label (g, c, prefix + upper, r.removeFromTop (12), muted, 12.f);
    }
    else if (hasFloorBound)
    {
        const auto upper = i18n::current() == i18n::Language::japanese
                         ? juce::String::fromUTF8 (u8"床 < −144 dBFS") : juce::String::fromUTF8 (u8"FLOOR < −144 dBFS");
        label (g, c, name, r.removeFromTop (12), muted, 12.f);
        valueLabel (reading, r.removeFromTop (15), 15.f);
        label (g, c, upper, r.removeFromTop (12), muted, 12.f);
    }
    else if (state.isNotEmpty())
    {
        if (! graph && r.getHeight() > 40) r = r.withSizeKeepingCentre (r.getWidth(), 40);
        label (g, c, name, r.removeFromTop (12), muted, 12);
        valueLabel (reading.replace (" ... ", juce::String::fromUTF8 (u8"…")), r.removeFromTop (15), 16);
        label (g, c, state, r.removeFromTop (12), muted, 12);
    }
    else
    {
        if (! graph && r.getHeight() > 41) r = r.withSizeKeepingCentre (r.getWidth(), 41);
        label (g, c, name, r.removeFromTop (graph ? 14 : 17), muted, 12.5f);
        valueLabel (reading, r.removeFromTop (graph ? 18 : 22), 17.5f);
    }
    if (! graph || r.getHeight() < 4) return;
    // InventoryEntry::trend is the worker's projection of this exact row's ResultSeries.
    // A gap is NaN, including at either edge. Do not invent isolated samples or bridge a gap.
    auto lo = std::numeric_limits<float>::infinity(), hi = -lo;
    for (const auto value : trend)
        if (std::isfinite (value)) { lo = std::min (lo, value); hi = std::max (hi, value); }
    if (! std::isfinite (hi - lo)) return;
    juce::Path shape;
    bool fresh = true;
    for (std::size_t i = 0; i < trend.size(); ++i)
    {
        if (! std::isfinite (trend[i])) { fresh = true; continue; }
        const float level = hi > lo ? (trend[i] - lo) / (hi - lo) : 0.5f;
        const Dot pt { float (r.getX()) + float (r.getWidth()) * float (i) / float (trend.size() - 1),
                       float (r.getBottom() - 1) - float (r.getHeight() - 2) * level };
        if (fresh) shape.startNewSubPath (pt);
        else shape.lineTo (pt);
        fresh = false;
    }
    g.setColour (gold.withAlpha (0.12f));
    g.strokePath (shape, juce::PathStrokeType (3.f));
    g.setColour (gold);
    g.strokePath (shape, juce::PathStrokeType (1.15f));
}
}
void paintAuto (juce::Graphics& g, const presentation::Context& c, const MeasurePresentation& view,
                const MeasureLayout& layout)
{
    using namespace plot;
    if (! layout.drawsInventory()) return;
    const auto& a = view.automatic;
    auto top = layout.header;
    juce::String detail;
    if (a.extra > 0)
        detail = i18n::current() == i18n::Language::japanese
               ? juce::String::fromUTF8 (u8"    追加 ") + juce::String (a.extra) + juce::String::fromUTF8 (u8" 点")
               : "    " + juce::String (a.extra) + (a.extra == 1 ? " extra point" : " extra points");
    const auto progress = a.decided > 0
        ? juce::String (a.measured) + " / " + juce::String (a.decided)
          + detail : juce::String();
    const auto path = view.pathState.isEmpty() ? i18n::tr ("DAW: UNKNOWN / PRE: UNKNOWN") : view.pathState;
    const auto missing = missingLabel (a, layout.compactInventory);
    const auto status = view.active() && a.status.isNotEmpty() ? localStatus (a.status) : path;
    if (layout.compactInventory)
    {
        auto line = top.removeFromTop (12);
        if (line.getWidth() >= 300)
            label (g, c, juce::String::fromUTF8 (u8"LEVEL × FREQ"), line.removeFromLeft (96), gold, 12);
        const auto stage = a.stage == SessionStage::complete ? i18n::tr ("Results") : stageLabel (a.stage);
        label (g, c, stage, line.removeFromLeft (74), gold, 12);
        if (a.decided > 0)
            label (g, c, juce::String (a.measured) + "/" + juce::String (a.decided), line,
                   cyan, 12, juce::Justification::centredRight);
        const auto caption = a.status.startsWith ("BLOCKED ") && view.disabledReason.isNotEmpty()
            ? view.disabledReason : status;
        label (g, c, missing.isNotEmpty() ? missing : caption, top, missing.isNotEmpty() ? gold : muted, 12);
    }
    else
    {
        label (g, c, juce::String::fromUTF8 (u8"LEVEL × FREQ"), top.removeFromLeft (136), gold, 18);
        label (g, c, stageLabel (a.stage), top.removeFromRight (layout.rail.getWidth()), gold, 14);
        label (g, c, progress, top.removeFromRight (detail.isEmpty() ? 140 : 220).reduced (12, 0), cyan, 14, juce::Justification::centredRight);
        if (missing.isNotEmpty())
            label (g, c, missing, top, gold, 14, juce::Justification::centredRight);
        else
            label (g, c, status, top, muted, 14, juce::Justification::centred);
    }
    if (layout.drawsTerrain())
    {
        surface (g, layout.main);
        terrain (g, c, a, layout.chart, layout.compactInventory, view.signal.selection.origin);
    }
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
        const bool show = (measured != nullptr || entry.displayOnlySummary()) && entry.reading.isNotEmpty();
        const auto bound = juce::String::fromUTF8 (u8"< −144 dBFS");
        const auto limited = show && (entry.state == bound || entry.state.endsWith (" " + bound));
        const auto state = limited ? entry.state.dropLastCharacters (bound.length()).trimEnd() : entry.state;
        const bool tone = show && entry.title == "DISTORTION" && state.startsWith ("THD ") && state.endsWith (" dBFS");
        const auto title = inventoryLabel (entry.title);
        card (g, c, box, limited && state.isNotEmpty() ? title + "   " + i18n::tr (state) : title,
              show ? entry.reading : juce::String::fromUTF8 (u8"—"), show ? entry.trend : std::vector<float> {},
              limited, limited || tone ? juce::String() : i18n::tr (state), tone ? state : juce::String());
    }
}
}
