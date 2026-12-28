#pragma once
// Included inside plot. A finished sweep or pink noise response: the same figure as
// the QUICK result, from this result's own points only.
// The readings under the figure belong to the point the figure marks.
inline void signalFocusLine (juce::Graphics& g, const presentation::Context& c, const ResultSeries& s, Box room,
                             const juce::String& xUnit, std::optional<double> marked, double origin = 0.,
                             const juce::String& note = {})
{
    const auto noteOnly = [&] { if (note.isNotEmpty()) signalNote (g, c, room, note, {}); };
    if (! marked) return noteOnly();
    const SampleBin* found = nullptr;
    for (const auto& bin : s.bins)
        if (bin.coherent && (found == nullptr || std::abs (bin.x - *marked) < std::abs (found->x - *marked))) found = &bin;
    if (found == nullptr) return noteOnly();
    const auto& b = *found;
    const bool ja = i18n::current() == i18n::Language::japanese;
    const auto at = xUnit == "Hz" ? measuredFrequencyText (b.x, false) : number (b.x - origin, 2) + " " + xUnit;
    auto text = ja ? at + juce::String::fromUTF8 (u8" の値") : "At " + at;
    const auto add = [&] (const char* name, const std::optional<double>& v, bool change) {
        if (! signal_hero::finite (v)) return;
        text << "    " << juce::String::fromUTF8 (name) << " "
             << (s.unit == "FS" ? number (*v, 3) + " FS" : change ? signal_hero::signedDb (*v) : number (*v, 2) + " " + s.unit);
    };
    add ("PRE", b.pre, false);
    add ("POST", b.post, s.unit == "dB");
    add (u8"Δ", b.delta, s.unit != "FS");
    if (note.isNotEmpty() && ! signalNote (g, c, room, note, text)) return;
    faceLabel (g, c, text, room, muted, 13);
}
inline bool paintResponseSignal (juce::Graphics& g, const presentation::Context& c, const ResultSeries& series,
                                 const MeasureLayout& standard, bool pink, bool left)
{
    namespace hero = signal_hero;
    const auto facts = hero::response (series);
    auto sentence = hero::responseSentence (facts, pink);
    // On the smallest screen the pink lead takes a line of its own, so "1 kHz" is not split.
    const auto lead = juce::String::fromUTF8 (u8"ピンクノイズで測定すると、");
    if (standard.main.getWidth() < 420 && facts.every() && sentence.text.startsWith (lead))
        sentence.text = lead + "\n" + sentence.text.substring (lead.length());
    const auto room = signalHeading (g, c, standard, sentence.text, sentence.reason, left);
    if (facts.peak)
    {
        response_hero::Figure figure;
        for (const auto& run : facts.runs)
        {
            figure.runs.emplace_back();
            for (const auto& p : run) figure.runs.back().push_back ({ p.hz, p.db });
        }
        figure.measured = facts.measured; figure.planned = facts.planned;
        figure.top = response_hero::niceEdge (std::max (0., facts.high));
        figure.bottom = -response_hero::niceEdge (std::max (0., -facts.low));
        figure.top = std::max (figure.top, -figure.bottom / 3.);
        figure.bottom = std::min (figure.bottom, -figure.top / 3.);
        auto panel = room.layout;
        // The QUICK figure keeps a line for its own sentence; here the sentence is above the panel.
        panel.main = panel.main.withTrimmedTop (room.compact ? -12 : -22);
        const juce::Graphics::ScopedSaveState saved (g);
        g.reduceClipRegion (room.layout.main);
        paintResponseHero (g, c, panel, figure, {}, false);
    }
    else faceLabel (g, c, juce::String::fromUTF8 (u8"—"), room.layout.main, muted, 22, juce::Justification::centred);
    if (room.compact) return true; // one line of readings does not fit there
    std::optional<double> marked;
    if (facts.peak && std::abs (facts.peak->db) >= 0.05) marked = facts.peak->hz;
    signalFocusLine (g, c, series, standard.controls, "Hz", marked);
    const auto range = facts.peak ? hero::placeText (facts.first) + hero::say (u8"〜", " - ") + hero::placeText (facts.last) : hero::dash();
    signalCard (g, c, standard, 0, hero::say (u8"最大の変化", "Largest change"),
                facts.peak ? hero::signedDb (facts.peak->db) : hero::dash(),
                facts.peak && std::abs (facts.peak->db) >= 0.05 ? hero::placeText (facts.peak->hz) : juce::String {});
    const bool speaks = facts.near1k && hero::isNear1k (facts.near1k->hz);
    signalCard (g, c, standard, 1, hero::say (u8"1 kHz 付近", "Near 1 kHz"),
                speaks ? hero::signedDb (facts.near1k->db) : hero::dash(),
                speaks ? measuredFrequencyText (facts.near1k->hz, false) : hero::say (u8"1 kHz は測定できていません", "1 kHz was not measured"));
    signalCard (g, c, standard, 2, hero::say (u8"測定範囲", "Measured range"), range,
                juce::String (int (facts.measured)) + " / " + juce::String (int (facts.planned)) + hero::say (u8" 点", " points"));
    return true;
}
