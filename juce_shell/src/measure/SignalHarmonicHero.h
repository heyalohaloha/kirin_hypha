#pragma once
// Included inside plot. One pillar of light per measured harmonic; none where nothing was measured.
inline bool paintHarmonicSignal (juce::Graphics& g, const presentation::Context& c, const ResultSeries& s,
                                 const MeasureLayout& standard, double fundamental, const juce::String& status, bool left)
{
    namespace hero = signal_hero;
    const auto facts = hero::harmonics (s, fundamental, status);
    const auto sentence = hero::harmonicSentence (facts);
    const auto room = signalHeading (g, c, standard, sentence.text, sentence.reason, left);
    auto plot = signalPlot (room);
    plot.removeFromTop (room.compact ? 0.f : 30.f); // the orders
    if (! facts.bars.empty() && plot.getWidth() > 60.f && plot.getHeight() > 30.f)
    {
        double floor = -144.;
        for (const auto& b : facts.bars) if (b.dbc) floor = std::min (floor, 24. * std::floor (*b.dbc / 24.));
        // The top is 20 dB over the loudest harmonic (in steps of 20, at most 0), with 80 dB or more in view.
        const double top = facts.largest ? std::max (floor + 80., std::min (0., 20. * std::ceil ((*facts.largest->dbc + 20.) / 20.))) : 0.;
        const auto height = [&] (double dbc) { return plot.getHeight() * float (juce::jlimit (0., 1., (dbc - floor) / (top - floor))); };
        signalRuler (g, c, plot, room.compact, floor, top, false, {});
        faceLabel (g, c, "dBc", { int (plot.getX()) - 48, int (plot.getY()) - (room.compact ? 8 : 28), 42, 18 }, muted, 12, juce::Justification::centredRight);
        const auto cell = plot.getWidth() / float (facts.bars.size());
        const int every = juce::jmax (1, int (std::ceil ((room.compact ? 40.f : 30.f) / cell)));
        for (std::size_t i = 0; i < facts.bars.size(); ++i)
        {
            const auto& bar = facts.bars[i];
            const auto x = plot.getX() + (float (i) + 0.5f) * cell;
            const bool loud = facts.largest && bar.order == facts.largest->order;
            if (int (i) % every == 0)
            {
                const auto half = int (cell * float (every) * 0.5f);
                if (! room.compact)
                    faceLabel (g, c, hero::japanese() ? juce::String (bar.order) + juce::String::fromUTF8 (u8"次") : "H" + juce::String (bar.order),
                               { int (x) - half, int (plot.getY()) - 28, half * 2, 18 }, loud ? gold : muted, 12, juce::Justification::centred);
                faceLabel (g, c, measuredFrequencyText (bar.hz, true), { int (x) - half, int (plot.getBottom()) + (room.compact ? 1 : 6), half * 2, room.compact ? 13 : 18 },
                           loud ? gold : muted, 12, juce::Justification::centred);
            }
            if (! bar.dbc) continue;
            const auto crown = plot.getBottom() - height (*bar.dbc);
            const auto width = juce::jlimit (2.f, 9.f, cell * 0.34f);
            const auto pillar = juce::Rectangle<float> (x - width * 0.5f, crown, width, plot.getBottom() - crown);
            g.setColour (gold.withAlpha (loud ? 0.16f : 0.07f));
            g.fillRoundedRectangle (pillar.expanded (width * 0.6f, 2.f), width);
            g.setGradientFill (juce::ColourGradient (gold.withAlpha (0.10f), x, plot.getBottom(), gold.withAlpha (loud ? 1.f : 0.72f), x, crown, false));
            g.fillRoundedRectangle (pillar, width * 0.5f);
            g.setColour (gold);
            g.fillEllipse (juce::Rectangle<float> (width + 1.f, width + 1.f).withCentre ({ x, crown }));
        }
        if (! room.compact && facts.largest)
        {
            const auto i = std::size_t (std::find_if (facts.bars.begin(), facts.bars.end(),
                [&] (const auto& b) { return b.order == facts.largest->order; }) - facts.bars.begin());
            const Dot tip { plot.getX() + (float (i) + 0.5f) * cell,
                            plot.getBottom() - height (*facts.largest->dbc) };
            signalMark (g, c, plot, tip.translated (0.f, -12.f), number (*facts.largest->dbc, 1) + " dBc");
        }
        if (facts.measured == 0)
            faceLabel (g, c, facts.total.belowLimit ? hero::say (u8"倍音は測定限界未満です", "Harmonics are below the limit of measurement")
                                                    : hero::say (u8"測定できた倍音はありません", "No harmonic was measured"),
                       plot.toNearestInt().withSizeKeepingCentre (int (plot.getWidth()), 22), muted, room.compact ? 12.f : 15.f, juce::Justification::centred);
        if (room.compact) // no line under the figure there
            faceLabel (g, c, hero::missingOrders (facts), plot.toNearestInt().removeFromTop (14), muted, 12.f, juce::Justification::centredRight);
    }
    if (room.compact) return true;
    signalFocusLine (g, c, s, standard.controls, "Hz",
                     facts.largest ? std::optional<double> { facts.largest->hz } : std::nullopt, 0., hero::missingOrders (facts));
    signalCard (g, c, standard, 0, facts.total.noise ? hero::say (u8"歪みとノイズ", "THD+N") : hero::say (u8"歪み（THD）", "Distortion (THD)"),
                facts.total.known() ? facts.total.value : hero::dash(),
                facts.total.belowLimit ? hero::say (u8"以下\n（測定限界）", "Measurement limit")
                    : facts.total.low.isNotEmpty() ? hero::say (u8"下限 ", "Low ") + facts.total.low : juce::String {});
    signalCard (g, c, standard, 1, hero::say (u8"最大の倍音", "Top harmonic"),
                facts.largest ? (hero::japanese() ? juce::String (facts.largest->order) + juce::String::fromUTF8 (u8" 次")
                                                  : "H" + juce::String (facts.largest->order)) : hero::dash(),
                facts.largest ? number (*facts.largest->dbc, 1) + juce::String::fromUTF8 (u8" dBc · ") + measuredFrequencyText (facts.largest->hz, false)
                              : juce::String {});
    signalCard (g, c, standard, 2, hero::say (u8"測定した倍音", "Harmonics read"),
                facts.bars.empty() ? hero::dash() : juce::String (facts.bars.front().order) + hero::say (u8"〜", " - ")
                    + juce::String (facts.bars.back().order) + hero::say (u8" 次", ""),
                facts.total.belowLimit && facts.measured == 0 && ! facts.bars.empty()
                    ? hero::say (u8"", "all ") + juce::String (int (facts.bars.size())) + hero::say (u8" 本とも\n限界より下", "\nbelow the limit")
                    : juce::String (int (facts.measured)) + " / " + juce::String (int (facts.bars.size())) + hero::say (u8" 本を\n測定", " measured"));
    return true;
}
