#pragma once
// Included inside plot, after AutoFaceText.h and MeasureFrequencyText.h.
// Both beams are levels, never a waveform: the receipt holds the gain of the tone, not its shape.
inline juce::String signalAnswerTone (const signal_answer::Answer& a)
{
    if (! a.pink) return measuredFrequencyText (a.hz, false);
    return i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (u8"ピンクノイズ") : juce::String ("Pink noise");
}
inline juce::String signalAnswerSentence (const signal_answer::Answer& a)
{
    const bool ja = i18n::current() == i18n::Language::japanese;
    const auto tone = signalAnswerTone (a);
    const auto size = number (std::abs (a.change), 2) + a.unit();
    if (a.loudness) // how loud it is to the ear, not its level at one frequency
    {
        const auto subject = tone + juce::String::fromUTF8 (a.pink ? u8"は、" : u8" の信号は、");
        if (std::abs (a.change) < 0.005)
            return ja ? subject + juce::String::fromUTF8 (u8"同じ音量で戻りました。") : tone + " came back at the same loudness.";
        if (ja) return subject + size + juce::String::fromUTF8 (a.change > 0. ? u8" 大きい音量で戻りました。" : u8" 小さい音量で戻りました。");
        return tone + " came back " + size + (a.change > 0. ? " louder." : " quieter.");
    }
    if (std::abs (a.change) < 0.005)
        return ja ? tone + juce::String::fromUTF8 (u8" の信号は、同じレベルで戻りました。") : tone + " came back at the same level.";
    if (ja) return tone + juce::String::fromUTF8 (u8" の信号は、") + size
                 + juce::String::fromUTF8 (a.change > 0. ? u8" 高いレベルで戻りました。" : u8" 低いレベルで戻りました。");
    return tone + " came back " + size + (a.change > 0. ? " higher." : " lower.");
}
inline void paintSignalAnswer (juce::Graphics& g, const presentation::Context& c, const signal_answer::Answer& a, Box room)
{
    const bool ja = i18n::current() == i18n::Language::japanese;
    auto chart = room.withTrimmedLeft (46).withTrimmedRight (16).withTrimmedTop (18).withTrimmedBottom (20);
    const double high = std::max ({ 0., std::ceil (a.returned() / 6.) * 6. });
    const double low = std::min (std::floor (std::min (a.sent, a.returned()) / 6.) * 6. - 12., high - 24.);
    const auto y = [&] (double db) { return float (chart.getY()) + float (chart.getHeight()) * float ((high - db) / (high - low)); };
    const auto left = float (chart.getX()), right = float (chart.getRight());
    double step = 48.;
    for (const auto s : { 3., 6., 12., 24. })
        if (s / (high - low) * chart.getHeight() >= 34.) { step = s; break; }
    for (auto db = std::floor (high / step) * step; db >= low - 0.001; db -= step)
    {
        line (g, { left, y (db) }, { right, y (db) }, grid.withAlpha (0.5f), 0.7f);
        label (g, c, number (db, 0), { chart.getX() - 41, juce::roundToInt (y (db)) - 9, 34, 18 }, muted, 13, juce::Justification::centredRight);
    }
    // 左の目盛と線の値は dBFS（大きさの計画は LUFS）、中央の大きい数は差の dB（LU）。軸の上に単位を書いて分ける。
    label (g, c, a.scale(), { chart.getX() - 45, chart.getY() - 18, 44, 14 }, muted, 12, juce::Justification::centredRight);
    const auto sent = y (a.sent), back = y (a.returned());
    const bool same = std::abs (a.change) < 0.005;
    // The room under what was sent, and the band the processing added or took away.
    g.setGradientFill (juce::ColourGradient (cyan.withAlpha (0.20f), left, std::max (sent, back), cyan.withAlpha (0.02f), left, y (low), false));
    g.fillRect (juce::Rectangle<float> (left, std::max (sent, back), right - left, y (low) - std::max (sent, back)));
    if (! same)
    {
        g.setGradientFill (juce::ColourGradient (gold.withAlpha (0.38f), left, back, gold.withAlpha (0.06f), left, sent, false));
        g.fillRect (juce::Rectangle<float> (left, std::min (sent, back), right - left, std::abs (sent - back)));
    }
    const auto beam = [&] (float at, juce::Colour ink) {
        line (g, { left, at }, { right, at }, ink.withAlpha (0.10f), 11.f);
        line (g, { left, at }, { right, at }, ink.withAlpha (0.22f), 5.f);
        line (g, { left, at }, { right, at }, ink, 2.2f);
    };
    if (! same) beam (sent, cyan);
    beam (back, gold);
    // Names sit outside the band, each on its own side, so neither covers a line.
    const auto name = [&] (float at, bool above, const char* japanese, const char* english, double db, juce::Colour ink) {
        const auto text = (ja ? juce::String::fromUTF8 (japanese) : juce::String (english)) + "  " + number (db, 2) + " " + a.scale();
        label (g, c, text, { chart.getX() + 12, juce::roundToInt (at) + (above ? -27 : 7), juce::jmin (260, chart.getWidth() - 24), 20 }, ink, 15);
    };
    const bool up = back <= sent;
    if (same) name (back, true, u8"送った音も戻った音も", "Sent and returned", a.sent, gold);
    else
    {
        name (back, up, u8"戻った音", "Returned", a.returned(), gold);
        name (sent, ! up, u8"送った音", "Sent", a.sent, cyan);
    }
    const auto middle = chart.toFloat().getCentreX();
    if (! same && std::abs (sent - back) > 14.f)
        g.fillPath ([&] {
            juce::Path arrow; // from what was sent to what came back
            arrow.addArrow ({ middle, sent, middle, back + (up ? 3.f : -3.f) }, 2.f, 11.f, 10.f);
            return arrow; }());
    // The one number: beside the arrow, on whichever side of the band has the room.
    const auto text = (a.change >= 0.005 ? "+" : "") + number (same ? 0. : a.change, 2) + a.unit();
    const auto face = labelFont (c, typography::TextRole::readout, typography::Composition::visualization);
    auto size = 52.f;
    while (size > 22.f && (text_style::shownWidth (labelFont (face, size), displaySigns (text)) > float (chart.getWidth()) * 0.45f
                           || size + 14.f > float (chart.getHeight()) * 0.34f)) size -= 1.f;
    const int height = juce::roundToInt (size) + 10;
    const auto below = y (low) - std::max (sent, back), over = std::min (sent, back) - float (chart.getY());
    const auto centre = below >= over ? std::max (sent, back) + below * 0.5f : float (chart.getY()) + over * 0.5f;
    label (g, c, text, { chart.getX(), juce::roundToInt (centre) - height / 2, chart.getWidth(), height }, gold, size, juce::Justification::centred);
}
inline void paintSignalAnswerCards (juce::Graphics& g, const presentation::Context& c, const signal_answer::Answer& a,
                                    const MeasureLayout& layout, double seconds, int repeats)
{
    const bool ja = i18n::current() == i18n::Language::japanese;
    const auto say = [ja] (const char* japanese, const char* english) {
        return ja ? juce::String::fromUTF8 (japanese) : juce::String (english); };
    const auto card = [&] (int i, const juce::String& title, const juce::String& value, const juce::String& note) {
        signalCard (g, c, layout, i, title, value, note); };
    card (0, say (u8"送った音", "Sent"), signalAnswerTone (a),
          number (a.loudness ? a.peak : a.sent) + " dBFS\n" + number (seconds, 2) + " s" + juce::String::fromUTF8 (u8" \u00d7 ") + juce::String (repeats));
    if (a.loudness)
    {
        card (1, "PRE", number (a.sent, 2), "LUFS-M");
        card (2, "POST", number (a.returned(), 2), "LUFS-M");
        return;
    }
    // "−132.4 dB 以下（測れる限界）": the number is the card, what it means is the note.
    const auto cut = a.distortion.indexOf (" dB");
    const bool known = cut > 0;
    const auto rest = known ? a.distortion.substring (cut + 3).trim() : juce::String {};
    const bool below = rest.isNotEmpty();
    card (1, say (u8"歪み（THD）", "Distortion (THD)"), known ? a.distortion.substring (0, cut + 3) : juce::String::fromUTF8 (u8"\u2014"),
          below ? say (u8"以下（測定限界）", "Measurement limit") : known ? juce::String {} : i18n::tr (a.distortion));
    card (2, say (u8"測定した倍音", "Harmonics read"), say (u8"", "to ") + measuredFrequencyText (a.top * 1000., false) + say (u8" まで", ""), {});
}
