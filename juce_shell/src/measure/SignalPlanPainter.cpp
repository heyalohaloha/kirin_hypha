#include "MeasureLayout.h"
namespace hypha::measure_face
{
namespace plot
{
const char* waveName (Wave w)
{
    switch (w)
    {
        case Wave::sine:      return "SINE";
        case Wave::sweep:     return "SWEEP";
        case Wave::twoTone:   return "2-TONE";
        case Wave::pink:      return "PINK";
        case Wave::chirp:     return "CHIRP";
        case Wave::step:      return "STEP";
        case Wave::burst:     return "BURST";
        case Wave::silence:   return "SILENCE";
        case Wave::impulse:   return "IMPULSE";
        case Wave::multi:     return "MULTI";
    }
    return "";
}
}
void paintSignal (juce::Graphics& g, const presentation::Context& c, const SignalSnapshot& snapshot,
                  const MeasureLayout& layout, const juce::String& fallback)
{
    using namespace plot;
    const auto& s = snapshot.selection;
    const auto caption = snapshot.status.startsWith ("BLOCKED ") ? i18n::tr (MeasureLayout::blockText (snapshot.status))
                       : snapshot.status.isNotEmpty() ? localStatus (snapshot.status) : fallback;
    auto top = layout.header;
    if (! s.usable())
    {
        label (g, c, i18n::tr ("SIGNAL PLAN"), top, gold, 15);
        g.setColour (juce::Colour (0xffc9bba8));
        g.setFont (labelFont (labelFont (c, typography::TextRole::action), 14.f));
        for (int i = 0; i < 8; ++i)
            text_style::drawText (g, MeasureLayout::displayFamily (MeasureLayout::familyAt (i)), layout.familyRow (i),
                        juce::Justification::centred, false);
        text_style::draw (g, caption.isEmpty() ? juce::String ("SIGNAL measurement is not ready") : displaySigns (caption),
                          layout.planPlot(), c, typography::TextRole::status,
                          juce::Justification::centred, 2);
        return;
    }
    label (g, c, i18n::tr ("SIGNAL PLAN") + juce::String::fromUTF8 (u8"  ·  dBFS / s"), top.removeFromLeft (210), gold, 18);
    label (g, c, MeasureLayout::displayFamily (s.family), top.removeFromRight (layout.rail.getWidth()), gold, 14);
    label (g, c, caption, top, muted, 13, juce::Justification::centred);
    if (layout.chart.getWidth() < 150 || layout.chart.getHeight() < 52) return;
    surface (g, layout.main.withRight (layout.planPlot().getRight()));
    auto chart = layout.planPlot().withTrimmedLeft (46)
                   .withTrimmedRight (16).withTrimmedTop (18).withTrimmedBottom (44);
    const auto x = [&] (double f) { return float (chart.getX()) + float (chart.getWidth()) * float (f); };
    int floorDb = -60;
    for (const auto& step : s.segments)
        if (step.wave != Wave::silence && step.peakDbfs < floorDb)
            floorDb = int (12.0 * std::floor (juce::jmax (-120.0, step.peakDbfs) / 12.0));
    const auto y = [&] (double db) {
        return float (chart.getY()) + float (chart.getHeight()) * float (juce::jlimit (0.0, 1.0, db / floorDb));
    };
    for (int db = 0; db >= floorDb; db -= 12)
    {
        line (g, { x (0), y (db) }, { x (1), y (db) }, grid);
        label (g, c, number (db, 0), { chart.getX() - 41, int (y (db)) - 9, 34, 18 },
               muted, 13, juce::Justification::centredRight);
    }
    double total = 0, elapsed = 0;
    for (const auto& step : s.segments) total += double (step.frames) / s.sampleRate;
    for (std::size_t i = 0; i < s.segments.size(); ++i)
    {
        const auto& step = s.segments[i];
        const auto start = elapsed;
        elapsed += double (step.frames) / s.sampleRate;
        const auto l = x (start / total), r = x (elapsed / total);
        const auto ink = i == s.focus ? cyan : gold;
        line (g, { l, y (0) - 9.f }, { l, y (floorDb) }, grid);
        if (step.wave != Wave::silence)
        {
            const auto h = y (step.peakDbfs);
            g.setGradientFill (juce::ColourGradient (ink.withAlpha (0.26f), l, h, ink.withAlpha (0.19f), l, y (floorDb), false));
            g.fillRect (juce::Rectangle<float> (l, h, r - l, y (floorDb) - h));
            line (g, { l, h }, { r, h }, ink.withAlpha (0.12f), 5.f);
            line (g, { l, h }, { r, h }, ink, 2.f);
        }
        const Box name { int (l), chart.getBottom() + 3, int (r - l), 20 };
        if (r - l >= 46) label (g, c, waveName (step.wave), name, ink, 15, juce::Justification::centred);
        if (r - l >= 72)
            label (g, c, number (start, 2) + juce::String::fromUTF8 (u8"–") + number (elapsed, 2) + " s", name.translated (0, 18),
                   muted, 12, juce::Justification::centred);
    }
    const auto& focus = s.segments[s.focus];
    const auto statistic = [&] (int i, const char* title, juce::String value, juce::String unit) {
        const auto area = layout.row (i, 3).withTrimmedLeft (layout.planInset());
        surface (g, area);
        g.setColour (grid);
        g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 4.f, 1.f);
        auto text = area.withSizeKeepingCentre (area.getWidth() - 14, juce::jmin (46, area.getHeight()));
        label (g, c, i18n::tr (title), text.removeFromTop (18), muted, 13);
        const int suffix = unit.isEmpty() ? 0 : unit == "s" ? 18 : 40;
        label (g, c, value, text.withTrimmedRight (suffix), gold, 21);
        if (suffix) label (g, c, unit, text.removeFromRight (suffix), muted, 13);
    };
    statistic (0, "TOTAL", number (total, 2), "s");
    statistic (1, "CURRENT", waveName (focus.wave), {});
    if (focus.wave == Wave::silence) statistic (2, "LEVEL", juce::String::fromUTF8 (u8"—"), {});
    else statistic (2, "LEVEL", number (focus.peakDbfs), "dBFS");
}
}
