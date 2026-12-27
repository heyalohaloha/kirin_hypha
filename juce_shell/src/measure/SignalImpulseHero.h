#pragma once
// Included inside plot. The aligned impulse: shown where it lives, never as a delay.
inline bool paintImpulseSignal (juce::Graphics& g, const presentation::Context& c, const ResultSeries& s,
                                const MeasureLayout& standard, double sampleRate, bool left)
{
    namespace hero = signal_hero;
    const auto facts = hero::impulse (s);
    const auto sentence = hero::impulseSentence (facts, sampleRate);
    const auto room = signalHeading (g, c, standard, sentence.text, sentence.reason, left);
    const auto plot = signalPlot (room);
    if (facts.peakMs && plot.getWidth() > 60.f && plot.getHeight() > 30.f)
    {
        const auto measured = [] (const SampleBin& b) { return b.coherent && std::isfinite (b.x) && signal_hero::finite (b.post); };
        double loud = 0.;
        for (const auto& b : s.bins) if (measured (b)) loud = std::max (loud, std::abs (*b.post));
        // The window holds everything above 2 % of the peak; its ends are on the axis.
        double first = *facts.peakMs, last = *facts.peakMs;
        for (const auto& b : s.bins)
            if (measured (b) && std::abs (*b.post) >= loud * 0.02) { first = std::min (first, b.x); last = std::max (last, b.x); }
        const auto span = std::max (0.25, last - first);
        const auto from = std::max (s.bins.front().x, first - span * 0.35), to = std::min (s.bins.back().x, last + span * 0.6);
        double high = 0., low = 0.;
        for (const auto& b : s.bins) if (measured (b)) { high = std::max (high, *b.post); low = std::min (low, *b.post); }
        const auto pad = std::max (1.e-9, (high - low) * 0.14);
        high += pad; low -= pad;
        if (to > from && high > low)
        {
            const auto at = [&] (double ms, double v) {
                return Dot { plot.getX() + float ((ms - from) / (to - from)) * plot.getWidth(),
                             plot.getY() + float ((high - v) / (high - low)) * plot.getHeight() };
            };
            signalRuler (g, c, plot, room.compact, low, high, false, {});
            signalRuler (g, c, plot, room.compact, from, to, true, "ms");
            {
                const juce::Graphics::ScopedSaveState saved (g);
                g.reduceClipRegion (plot.expanded (0.f, 8.f).toNearestInt());
                // The measured points carry the figure; the line between them is only a guide.
                std::vector<Dot> run;
                const auto guide = [&] {
                    g.setColour (gold.withAlpha (0.36f));
                    if (run.size() > 1)
                        g.strokePath (signalPath (run), juce::PathStrokeType (room.compact ? 1.f : 1.3f, juce::PathStrokeType::curved,
                                                                              juce::PathStrokeType::rounded));
                    run.clear();
                };
                for (const auto& b : s.bins)
                {
                    if (measured (b)) run.push_back (at (b.x, *b.post));
                    else guide();
                }
                guide();
                const auto dot = room.compact ? 3.2f : 5.4f;
                for (const auto& b : s.bins)
                {
                    if (! measured (b)) continue;
                    const auto p = at (b.x, *b.post);
                    line (g, at (b.x, 0.), p, gold.withAlpha (0.8f), room.compact ? 1.f : 1.4f);
                    g.setColour (gold);
                    g.fillEllipse (juce::Rectangle<float> (dot, dot).withCentre (p));
                }
            }
            double value = 0.;
            for (const auto& b : s.bins) if (measured (b) && b.x == *facts.peakMs) value = *b.post;
            const auto tip = at (*facts.peakMs, value);
            signalRing (g, tip);
            if (! room.compact)
                signalMark (g, c, plot, tip.translated (4.f, 4.f),
                            hero::milliseconds (*facts.peakMs) + juce::String::fromUTF8 (u8" · ") + number (*facts.peakDb, 2) + " dB");
        }
    }
    else if (! facts.peakMs) faceLabel (g, c, hero::dash(), room.layout.main, muted, 22, juce::Justification::centred);
    if (room.compact) return true;
    signalFocusLine (g, c, s, standard.controls, "ms", facts.peakMs, 0.,
                     facts.peakMs ? hero::say (u8"点が測定した値", "Dots are measured values") : juce::String {});
    signalCard (g, c, standard, 0, hero::say (u8"最大点", "Loudest point"),
                facts.peakMs ? hero::milliseconds (*facts.peakMs) : hero::dash(),
                facts.peakDb ? number (*facts.peakDb, 2) + " dB" : juce::String {});
    signalCard (g, c, standard, 1, hero::say (u8"60 dB 下がるまで", "To -60 dB"), hero::underOneSample (facts.tail, sampleRate) ? hero::oneSample() : facts.tail.text(), {});
    signalCard (g, c, standard, 2, hero::say (u8"前の響き", "Pre-ringing"), facts.preRing.isNotEmpty() ? facts.preRing : hero::dash(),
                juce::String (int (facts.measured)) + " / " + juce::String (int (facts.planned)) + hero::say (u8" 点を\n測定", " points"));
    return true;
}
