#pragma once

// 内部の実装の断片: HyphaCaptureHistoryPainter.cpp の中で取り込む。
// LEVEL の図の見出しは 1 行。色の印で線と超えの印が何かを言い、同じ事を 2 回書かない。
namespace
{
struct HeaderFacts
{
    bool delta = false, chain = false;
    juce::String status, maximumMomentary, maximumPeak, peakTime;
};

// 時間の幅（−60 秒）はどの大きさでも時間の軸が言う。
void paintHeader (juce::Graphics& g, juce::Rectangle<int> words, const HeaderFacts& facts,
                  presentation::Context presentation)
{
    const auto font = monoFont (presentation, typography::TextRole::historyLegend,
                                typography::Composition::visualization);
    g.setFont (monoFont (presentation, typography::TextRole::historyLegend, typography::Composition::visualization));
    const auto width = [&] (const juce::String& t) {
        return juce::roundToInt (std::ceil (text_style::shownWidth (font, t))) + 2; };
    const auto name = juce::String::fromUTF8 (facts.chain ? u8"● PRE→POST M" : facts.delta ? u8"● Δ M LU" : u8"● M LUFS");
    const auto peakLong = juce::String::fromUTF8 (u8"TP > −1 dBTP");
    const auto peakShort = juce::String::fromUTF8 (u8"TP>−1");
    const auto most = i18n::tr ("Max") + " ";
    const auto maxM = facts.maximumMomentary.isEmpty() ? juce::String() : most + facts.maximumMomentary;
    const auto maxTp = facts.maximumPeak.isEmpty() ? juce::String() : most + facts.maximumPeak;
    const auto maxTpAt = maxTp.isEmpty() ? juce::String() : maxTp + " (" + facts.peakTime + ")";
    // TP の凡例の印は、図の上端の印と同じ形（角の丸い短い縦線）を描く。
    constexpr int markRoom = 8;
    struct Part { juce::String text; juce::Colour colour; int space; bool mark = false; };
    // 狭い順に削る: TP の長い名 → 最大の時刻 → 最大の値。
    std::vector<Part> parts;
    for (int level = 1; level < 5; ++level)
    {
        parts.clear();
        parts.push_back ({ name, COL_SPECTRUM_POST, 0 });
        if (facts.status.isNotEmpty()) parts.push_back ({ facts.status, COL_TEXT_SECONDARY, 10 });
        if (level < 4 && maxM.isNotEmpty()) parts.push_back ({ maxM, COL_OBSERVATORY_VALUE, 6 });
        if (! facts.delta) parts.push_back ({ level < 2 ? peakLong : peakShort, COL_TRUE_PEAK, 12, true });
        if (level < 4 && maxTp.isNotEmpty())
            parts.push_back ({ level < 3 ? maxTpAt : maxTp, COL_OBSERVATORY_VALUE, 6 });
        int total = 0;
        for (const auto& part : parts) total += part.space + (part.mark ? markRoom : 0) + width (part.text);
        if (total <= words.getWidth()) break;
    }
    for (const auto& part : parts)
    {
        words.removeFromLeft (part.space);
        if (words.getWidth() <= 0) break;
        g.setColour (part.colour);
        if (part.mark)
        {
            const auto room = words.removeFromLeft (juce::jmin (markRoom, words.getWidth())).toFloat();
            g.fillRoundedRectangle (room.getX() + 1.0f, room.getCentreY() - 4.5f, 2.5f, 9.0f, 1.25f);
        }
        text_style::drawEllipsized (g, part.text, words.removeFromLeft (juce::jmin (words.getWidth(), width (part.text))),
                                    juce::Justification::centredLeft);
    }
}

// HOLD・指を重ねた点・選んだ区間の細かい値は、図の左上に札で出す（見出しと図の高さは変えない）。
void paintDetail (juce::Graphics& g, juce::Rectangle<float> plot, const juce::String& detail,
                  presentation::Context presentation)
{
    if (detail.isEmpty()) return;
    const auto font = monoFont (presentation, typography::TextRole::historyLegend,
                                typography::Composition::visualization);
    g.setFont (monoFont (presentation, typography::TextRole::historyLegend, typography::Composition::visualization));
    // 数と単位を残す：入らない時は間を詰め、次に「保持中」の語、次に時刻を落とす（末尾を切らない）。
    const auto fits = [&] (const juce::String& text)
    { return text_style::shownWidth (font, text) + 14.0f <= plot.getWidth() - 4.0f; };
    auto shown = detail;
    if (! fits (shown)) shown = shown.replace ("   |   ", " | ").replace ("   ", "  ");
    if (! fits (shown) && shown.contains (" | ")) shown = shown.fromFirstOccurrenceOf (" | ", false, false);
    if (! fits (shown) && shown.contains ("  M ")) shown = "M " + shown.fromFirstOccurrenceOf ("  M ", false, false);
    const auto wanted = text_style::shownWidth (font, shown) + 14.0f;
    const auto box = juce::Rectangle<float> (plot.getX() + 2.0f, plot.getY() + 2.0f,
                                             juce::jmin (wanted, plot.getWidth() - 4.0f), 19.0f);
    g.setColour (BG.withAlpha (0.90f));
    g.fillRoundedRectangle (box, 3.0f);
    g.setColour (COL_OBSERVATORY_VALUE);
    text_style::drawEllipsized (g, shown, box.toNearestInt().reduced (6, 0), juce::Justification::centredLeft);
}
}
