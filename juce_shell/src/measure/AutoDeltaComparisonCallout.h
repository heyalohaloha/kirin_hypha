#pragma once
#include "../HyphaDisplayNumber.h"
#include "../HyphaTextStyle.h"
#include "../HyphaTheme.h"
#include "AutoRunComparisonFrequency.h"
#include "../HyphaLanguage.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>

namespace hypha::measure_face::auto_comparison
{
class DeltaComparisonCallout final : public juce::Component
{
public:
    DeltaComparisonCallout (Result observed, juce::String text) : summary (std::move (observed))
    {
        using hypha::i18n::tr;
        setTitle (tr ("Compare AUTO results"));
        title.setText (tr ("Matched frequencies: B minus A (dB)"), juce::dontSendNotification);
        title.setJustificationType (juce::Justification::centredLeft);
        title.setTitle (title.getText());
        summaryText.setReadOnly (true);
        summaryText.setMultiLine (true, true);
        summaryText.setScrollbarsShown (true);
        summaryText.setCaretVisible (false);
        summaryText.setFont (hypha::nativeTextFontLike (hypha::labelFont (hypha::labelFont (hypha::presentation::defaultContext(),
            hypha::typography::TextRole::body), 14.f))); // the default face garbles Japanese in Logic
        summaryText.setText (std::move (text), false);
        summaryText.setTitle (tr ("Compare AUTO results"));
        const auto available = makeFrequencyPlot (summary, 440, 160);
        choices = available.choices;
        choose.setComponentID ("auto-compared-frequency-condition");
        choose.setTitle (tr ("Choose one input condition"));
        choose.setTextWhenNothingSelected (tr ("Choose one input condition"));
        int n = 0;
        for (const auto& x : choices)
        {
            ++n;
            const auto item = juce::String (n) + ". " + juce::String::fromUTF8 (x.channel.c_str()) + "  /  "
                + hypha::display_number::fixed (x.inputDbfs, 4) + " dBFS  /  " + juce::String (static_cast<juce::int64> (x.frames))
                + " " + tr ("samples per point") + "  /  " + juce::String (static_cast<int> (x.repeats))
                + " " + tr ("repeats") + "  /  " + tr ("wave") + " " + juce::String (static_cast<int> (x.waveform));
            choose.addItem (item, n);
        }
        if (choices.size() == 1) choose.setSelectedId (1, juce::dontSendNotification);
        choose.onChange = [this] { refreshPlot(); };
        close.setButtonText (tr ("Close"));
        close.onClick = [this] {
            if (auto* popover = findParentComponentOfClass<juce::CallOutBox>()) popover->dismiss();
        };
        for (auto* c : { static_cast<juce::Component*> (&title), static_cast<juce::Component*> (&summaryText),
                         static_cast<juce::Component*> (&choose), static_cast<juce::Component*> (&close) })
            addAndMakeVisible (*c);
    }
    static juce::Rectangle<int> contentBoundsForEditor (int width, int height) noexcept
    {
        return { 0, 0, juce::jlimit (0, 540, width - 36), juce::jlimit (0, 426, height - 34) };
    }
    struct Layout { juce::Rectangle<int> title, choose, close, graph, summary; };
    static Layout layOut (juce::Rectangle<int> bounds) noexcept
    {
        auto area = bounds.reduced (8);
        Layout out;
        out.title = area.removeFromTop (24);
        out.choose = area.removeFromTop (26).reduced (0, 1);
        auto closing = area.removeFromBottom (27);
        out.close = closing.removeFromRight (82).reduced (1);
        out.graph = area.removeFromBottom (juce::jmin (172, area.getHeight() / 2)).reduced (2);
        out.summary = area.reduced (0, 4);
        return out;
    }
    void resized() override
    {
        const auto layout = layOut (getLocalBounds());
        title.setBounds (layout.title);
        choose.setBounds (layout.choose);
        close.setBounds (layout.close);
        graph = layout.graph;
        summaryText.setBounds (layout.summary);
        refreshPlot();
    }
    const FrequencyPlot& plotted() const noexcept { return plot; }
    juce::Rectangle<int> plotFrame() const noexcept { return graph; }
    std::array<juce::String, 3> deltaAxisText() const
    {
        if (plot.state != FrequencyPlot::State::ready) return {};
        const auto scale = hypha::display_number::fixedAscii (plot.topDeltaDb, 2) + " dB";
        return { "+" + scale, "0 dB", juce::String::charToString (0x2212) + scale };
    }

    juce::Rectangle<int> deltaAxisFrame (float y) const noexcept
    { return { graph.getX() + 4, juce::roundToInt (y) - 8, plot.plotLeft - 8, 16 }; }
    juce::Rectangle<int> plotLegendFrame() const noexcept
    { return { graph.getX() + plot.plotLeft, graph.getY(), graph.getWidth() - plot.plotLeft - 5, 17 }; }

    static juce::Font axisFont()
    {
        return hypha::nativeTextFontLike (hypha::labelFont (hypha::labelFont (hypha::presentation::defaultContext(),
            hypha::typography::TextRole::body), 12.f));
    }

    void paint (juce::Graphics& g) override
    {
        using hypha::i18n::tr;
        if (graph.isEmpty()) return;
        const juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (graph);
        g.setColour (juce::Colour {0xff171612});
        g.fillRoundedRectangle (graph.toFloat(), 4.f);
        g.setFont (hypha::labelFont (axisFont(), 12.f));
        if (plot.state != FrequencyPlot::State::ready)
        {
            const auto key = plot.state == FrequencyPlot::State::chooseSlice ? "Choose one input condition"
                           : plot.state == FrequencyPlot::State::compactText ? "See the matched values above"
                           : "No matched frequencies for the graph";
            g.setColour (juce::Colour {0xffedcf96});
            hypha::text_style::drawText (g, key, graph.reduced (5), juce::Justification::centred);
            return;
        }
        const auto left = graph.getX() + plot.plotLeft;
        const auto right = left + plot.plotWidth;
        const auto zero = graph.getY() + plot.plotTop + plot.plotHeight * 0.5f;
        const auto bottom = graph.getY() + plot.plotTop + plot.plotHeight;
        g.setColour (juce::Colour {0xff8e8068});
        g.drawHorizontalLine (juce::roundToInt (zero), static_cast<float> (left), static_cast<float> (right));
        g.setColour (juce::Colour {0xffeddfd4});
        const auto ticks = deltaAxisText();
        const auto axis = [&] (const juce::String& tick, float y) {
            hypha::text_style::drawText (g, tick, deltaAxisFrame (y), juce::Justification::centredLeft, false);
        };
        axis (ticks[0], static_cast<float> (graph.getY() + plot.plotTop));
        axis (ticks[1], zero);
        axis (ticks[2], static_cast<float> (bottom));
        hypha::text_style::drawText (g, hypha::display_number::fixedAscii (plot.lowHz, 1) + " Hz", juce::Rectangle<int> {left, bottom + 4, 88, 16}, juce::Justification::centredLeft);
        hypha::text_style::drawText (g, hypha::display_number::fixedAscii (plot.highHz, 1) + " Hz", juce::Rectangle<int> {right - 82, bottom + 4, 91, 16}, juce::Justification::centredRight);
        hypha::text_style::drawText (g, "Matched frequencies only; no connecting lines", plotLegendFrame(),
                          juce::Justification::centredLeft);
        g.setColour (juce::Colour {0xff69d9de});
        for (const auto& p : plot.points)
            g.fillEllipse (graph.getX() + float (p.x) - 2.5f, graph.getY() + float (p.y) - 2.5f, 5.f, 5.f);
    }
private:
    void refreshPlot()
    {
        const auto id = choose.getSelectedId();
        const auto selected = id > 0 && static_cast<std::size_t> (id) <= choices.size()
            ? std::optional<FrequencySlice> (choices[static_cast<std::size_t> (id - 1)]) : std::nullopt;
        plot = makeFrequencyPlot (summary, graph.getWidth(), graph.getHeight(), selected);
        if (plot.state == FrequencyPlot::State::ready)
        {
            const auto font = axisFont();
            int left = plot.plotLeft;
            for (const auto& tick : deltaAxisText())
                left = juce::jmax (left, font.getStringWidth (tick) + 8);
            // Keep the right endpoint fixed when the tick labels need a wider margin.
            const int width = plot.plotWidth - (left - plot.plotLeft);
            if (width < 1)
            {
                plot.state = FrequencyPlot::State::compactText;
                plot.points.clear();
            }
            else
            {
                for (auto& point : plot.points)
                    point.x = left + (point.x - plot.plotLeft) * width / plot.plotWidth;
                plot.plotLeft = left;
                plot.plotWidth = width;
            }
        }
        repaint (graph);
    }
    const Result summary; // editor snapshot after provenance checks; never consult the processor again
    std::vector<FrequencySlice> choices;
    FrequencyPlot plot;
    juce::Rectangle<int> graph;
    juce::Label title;
    juce::TextEditor summaryText;
    juce::ComboBox choose;
    juce::TextButton close;
};
}
