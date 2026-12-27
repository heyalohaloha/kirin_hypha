#pragma once
// Included inside plot. Attack/release: the level sent and the level returned, over time.
inline bool paintEnvelopeSignal (juce::Graphics& g, const presentation::Context& c, const ResultSeries& s,
                                 const MeasureLayout& standard, bool left)
{
    namespace hero = signal_hero;
    const auto facts = hero::envelope (s);
    const auto sentence = hero::envelopeSentence (facts);
    const auto room = signalHeading (g, c, standard, sentence.text, sentence.reason, left);
    auto plot = signalPlot (room);
    if (! room.compact) signalUnit (g, c, plot, "dBFS");
    const auto paired = [] (const SampleBin& b) { return b.coherent && std::isfinite (b.x) && signal_hero::finite (b.pre) && signal_hero::finite (b.post); };
    double low = 0., high = -1.e9, last = 0.;
    for (const auto& b : s.bins)
    {
        if (std::isfinite (b.x)) last = std::max (last, b.x);
        if (! paired (b)) continue;
        low = std::min ({ low, *b.pre, *b.post }); high = std::max ({ high, *b.pre, *b.post });
    }
    if (facts.measured && last > 0. && plot.getWidth() > 60.f && plot.getHeight() > 30.f)
    {
        high = 6. * std::ceil ((high + 3.) / 6.);
        low = 6. * std::floor ((low - 3.) / 6.);
        const auto at = [&] (double ms, double db) {
            return Dot { plot.getX() + float (ms / last) * plot.getWidth(), plot.getY() + float ((high - db) / (high - low)) * plot.getHeight() };
        };
        signalRuler (g, c, plot, room.compact, low, high, false, {});
        signalRuler (g, c, plot, room.compact, 0., last, true, "ms");
        std::vector<Dot> sent, back;
        std::optional<std::pair<Dot, Dot>> widest;
        const auto flush = [&] {
            if (sent.size() > 1)
            {
                // Only between two curves of the same unbroken run.
                auto body = signalPath (sent);
                const auto lower = signalPath (back); // the iterator reads it while it walks
                juce::PathFlatteningIterator walk (lower, {}, 0.2f);
                std::vector<Dot> under { back.front() };
                while (walk.next()) under.push_back ({ walk.x2, walk.y2 });
                for (auto i = under.rbegin(); i != under.rend(); ++i) body.lineTo (*i);
                body.closeSubPath();
                g.setColour (gold.withAlpha (0.20f));
                g.fillPath (body);
            }
            signalCurve (g, sent, cyan, room.compact);
            signalCurve (g, back, gold, room.compact);
            sent.clear(); back.clear();
        };
        for (const auto& b : s.bins)
        {
            if (! paired (b)) { flush(); continue; }
            sent.push_back (at (b.x, *b.pre)); back.push_back (at (b.x, *b.post));
            if (*b.post - *b.pre == *facts.widest && ! widest) widest = { sent.back(), back.back() };
        }
        flush();
        if (! room.compact)
        {
            signalSides (g, c, plot);
            if (widest && std::abs (*facts.widest) >= 0.05)
                signalMark (g, c, plot, { widest->first.x, (widest->first.y + widest->second.y) * 0.5f }, hero::signedDb (*facts.widest));
        }
    }
    if (room.compact) return true;
    std::optional<double> marked;
    if (facts.widest && std::abs (*facts.widest) >= 0.05)
        for (const auto& b : s.bins)
            if (! marked && paired (b) && *b.post - *b.pre == *facts.widest) marked = b.x;
    signalFocusLine (g, c, s, standard.controls, "ms", marked);
    const auto note = [&] (const hero::Time& t, const hero::Time& wide) {
        if (! t.known && facts.same()) return hero::say (u8"変化が\nありません", "No change");
        juce::String text = t.known ? hero::say (u8"63% まで", "to 63%") : juce::String {};
        if (wide.known)
            text << (text.isEmpty() ? juce::String {} : juce::String ("\n"))
                 << hero::say (u8"10〜90% は\n", "10-90%\n") << wide.text();
        return text;
    };
    signalCard (g, c, standard, 0, hero::say (u8"アタック", "Attack"), facts.attack.text(), note (facts.attack, facts.attackWide));
    signalCard (g, c, standard, 1, hero::say (u8"リリース", "Release"), facts.release.text(), note (facts.release, facts.releaseWide));
    signalCard (g, c, standard, 2, hero::say (u8"最大の差", "Largest difference"),
                facts.widest ? hero::signedDb (*facts.widest) : hero::dash(),
                juce::String (int (facts.measured)) + " / " + juce::String (int (facts.planned)) + hero::say (u8" 点", " points"));
    return true;
}
// Step: the waveform around the jump. Time is counted from the jump.
inline bool paintStepSignal (juce::Graphics& g, const presentation::Context& c, const ResultSeries& s,
                             const MeasureLayout& standard, double sampleRate, bool left)
{
    namespace hero = signal_hero;
    const auto facts = hero::step (s);
    const bool atOnce = hero::underOneSample (facts.settle, sampleRate);
    const auto sentence = hero::stepSentence (facts, sampleRate);
    const auto room = signalHeading (g, c, standard, sentence.text, sentence.reason, left);
    auto plot = signalPlot (room);
    if (! room.compact) signalUnit (g, c, plot, "FS");
    std::optional<double> jump;
    double end = 0.;
    for (const auto& b : s.bins)
    {
        if (! jump && hero::finite (b.pre) && hero::finite (s.bins.front().pre) && *b.pre != *s.bins.front().pre) jump = b.x;
        if (std::isfinite (b.x)) end = std::max (end, b.x);
    }
    if (jump && end > *jump && plot.getWidth() > 60.f && plot.getHeight() > 30.f)
    {
        // Six settling times are enough to see the shape; the whole take when none was found.
        const auto after = facts.settle.known ? std::min (end - *jump, std::max (10., 6. * facts.settle.ms)) : end - *jump;
        const auto from = -after * 0.12;
        double high = 0., low = 0.;
        for (const auto& b : s.bins)
            for (const auto& v : { b.pre, b.post })
                if (hero::finite (v)) { high = std::max (high, *v); low = std::min (low, *v); }
        const auto pad = std::max (1.e-6, (high - low) * 0.18);
        high += pad; low -= pad;
        const auto at = [&] (double ms, double v) {
            return Dot { plot.getX() + float ((ms - from) / (after - from)) * plot.getWidth(),
                         plot.getY() + float ((high - v) / (high - low)) * plot.getHeight() };
        };
        signalRuler (g, c, plot, room.compact, low, high, false, {});
        signalRuler (g, c, plot, room.compact, from, after, true, "ms");
        {
            const juce::Graphics::ScopedSaveState saved (g);
            g.reduceClipRegion (plot.expanded (0.f, 8.f).toNearestInt());
            std::vector<Dot> sent, back;
            const auto flush = [&] { signalCurve (g, sent, cyan, room.compact); signalCurve (g, back, gold, room.compact); sent.clear(); back.clear(); };
            for (const auto& b : s.bins)
            {
                if (! (b.coherent && hero::finite (b.pre) && hero::finite (b.post))) { flush(); continue; }
                sent.push_back (at (b.x - *jump, *b.pre)); back.push_back (at (b.x - *jump, *b.post));
            }
            flush();
        }
        if (! room.compact)
        {
            signalSides (g, c, plot);
            if (facts.settle.known && ! atOnce && facts.settle.ms < after)
            {
                const auto x = at (facts.settle.ms, 0.).x;
                line (g, { x, plot.getY() + 24.f }, { x, plot.getBottom() }, gold.withAlpha (0.55f), 1.f);
                signalMark (g, c, plot, { x, plot.getY() + plot.getHeight() * 0.2f }, facts.settle.text());
            }
        }
    }
    if (room.compact) return true;
    std::optional<double> marked;
    if (jump && facts.settle.known && ! atOnce) marked = *jump + facts.settle.ms;
    signalFocusLine (g, c, s, standard.controls, "ms", marked, jump.value_or (0.)); // counted from the jump, as the axis
    std::size_t measured = 0;
    for (const auto& b : s.bins) if (b.coherent && hero::finite (b.post)) ++measured;
    signalCard (g, c, standard, 0, hero::say (u8"落ち着くまで", "Settling time"), atOnce ? hero::oneSample() : facts.settle.text(), {});
    signalCard (g, c, standard, 1, hero::say (u8"行き過ぎ", "Overshoot"),
                facts.over ? number (*facts.over, 1) + "%" : hero::dash(), {});
    signalCard (g, c, standard, 2, hero::say (u8"測定できた点", "Measured points"),
                juce::String (int (measured)) + " / " + juce::String (int (s.bins.size())), {});
    return true;
}
