// Included after the private BALANCE plot and legend helpers.
namespace
{
struct ChartFirstHeader
{
    juce::Rectangle<int> title, first, other, now;
    juce::String playing;
    bool rangeOnSecondRow = false;
};

// 図の中の案内（2 行まで）。線と重ならないよう、字の後ろに面の色の下地を敷く。
void paintChartNotice (juce::Graphics& g, juce::Rectangle<int> chart, const juce::StringArray& parts)
{
    auto rows = chart.withSizeKeepingCentre (chart.getWidth(), 20 * parts.size());
    float widest = 0.0f;
    for (const auto& part : parts)
        widest = juce::jmax (widest, text_style::shownWidth (g.getCurrentFont(), part));
    {
        const juce::Graphics::ScopedSaveState saved (g);
        g.setColour (BG);
        g.fillRoundedRectangle (rows.withSizeKeepingCentre (juce::jmin (rows.getWidth(), juce::roundToInt (widest) + 20),
                                                            rows.getHeight() + 8).toFloat(), 4.0f);
    }
    for (const auto& part : parts)
        text_style::drawEllipsized (g, part, rows.removeFromTop (20), juce::Justification::centred);
}

// 線が無いときの図の中の文。曲が無い・準備が進まないときは理由と次の手を 2 行で言う。
juce::StringArray balanceEmptyParts (const State& state)
{
    if (const auto notice = stallNotice (state, 3); ! state.songs.empty() && notice.shown())
        return { notice.heading, notice.next };
    if (aSpectrumReady (state))
        for (size_t i = 0; i < state.songs.size() && i < state.songFacts.size(); ++i)
            if (state.songs[i].id == state.songId && limitedReference (state.songFacts[i].sampleRateHz))
                return { "A only. Choose a 48 kHz song to compare" };
    auto parts = juce::StringArray::fromTokens (state.songs.empty() ? noSongsText : "REFERENCE VALUES ARRIVE FROM KIRIN OS", "/", "");
    parts.trim();
    return parts;
}

}

juce::String chartFirstAudibleB (const State& state)
{
    if (! state.transportPlaying || ! state.bSelected || ! state.audibleHeard || state.audibleComparisonSlot != 3)
        return {};
    if (state.audibleSongId.isEmpty()) return {};
    const bool japanese = i18n::current() == i18n::Language::japanese;
    if (state.followA)
    {
        const auto phrase = japanese ? juce::String::fromUTF8 (u8"B再生中：曲全体をAの位置から")
                                     : juce::String ("B plays the whole song from A's position");
        return std::abs (state.audibleFollowOffsetSeconds) < 0.005
            ? phrase : phrase + " (" + followOffsetText (state.audibleFollowOffsetSeconds) + ")";
    }
    const auto section = playingSection (state);
    if (section.startsWith ("B CHORUS ") && section.endsWith (" LOOP"))
    {
        const auto times = section.substring (9).dropLastCharacters (5).replace ("-", juce::String::fromUTF8 (u8"–"));
        return japanese ? juce::String::fromUTF8 (u8"B再生中：サビ ") + times + juce::String::fromUTF8 (u8"を繰り返し")
                        : "B plays chorus " + times + ", looping";
    }
    if (section.isEmpty()) return {};
    if (! japanese) return "B plays: " + section.substring (2);
    const auto localized = i18n::tr (section);
    return juce::String::fromUTF8 (u8"B再生中：") + (localized.startsWith ("B") ? localized.substring (1).trimStart() : localized);
}

namespace
{
juce::Font chartFirstFont (presentation::Context context)
{
    return minimumLabelFont (labelFont (context, typography::TextRole::legend, typography::Composition::visualization), 12.0f, true);
}

ChartFirstHeader chartFirstHeader (juce::Rectangle<float> bounds, const State& state, presentation::Context context,
                                   const std::vector<LegendEntry>& entries)
{
    ChartFirstHeader layout;
    auto header = bounds.removeFromTop (chart_first::headerHeight).reduced (9.0f, 2.0f).toNearestInt();
    const auto font = chartFirstFont (context);
    layout.title = header.removeFromLeft (referenceTextWidth (font, "BALANCE") + 12);
    header.removeFromLeft (4);
    layout.first = header.removeFromLeft (referenceTextWidth (font, entries.front().text) + legendItemExtra + AWindowControl::arrowWidth);
    header.removeFromLeft (6);
    layout.playing = chartFirstAudibleB (state);
    const bool hasRange = ! state.overlay.all && entries.size() >= 3 && entries[2].text == targetRangeLegend;
    const int other = ! state.overlay.all && entries.size() > 1 ? referenceTextWidth (font, entries[1].text) + legendItemExtra : 0;
    const int range = hasRange ? referenceTextWidth (font, entries[2].text) + legendItemExtra : 0;
    if (layout.playing.isNotEmpty())
    {
        const auto desired = referenceTextWidth (font, layout.playing) + 4;
        if (desired + other + 5 <= header.getWidth())
        {
            layout.now = header.removeFromRight (desired);
            header.removeFromRight (5);
        }
    }
    // The grey band never loses its meaning: move its whole legend, not the band.
    layout.rangeOnSecondRow = hasRange && other + range > header.getWidth();
    layout.other = header;
    return layout;
}

void paintChartFirstBalance (juce::Graphics& g, juce::Rectangle<float> bounds, const State& state, presentation::Context context)
{
    const auto sources = balanceSources (state);
    auto entries = legendEntries (sources, state);
    if (! state.overlay.all && sources.target == nullptr && sources.chosen != nullptr)
        entries[1].text = cuePartLegend ("B", sources.chosen->part, 0.0, 0.0, false);
    if (! state.overlay.all && sources.chosen && state.audibleHeard && state.audibleComparisonSlot == 3
         && state.audibleSongId.isNotEmpty() && state.audibleSongId != state.songId && entries.size() > 1)
        entries[1].text = i18n::current() == i18n::Language::japanese ? juce::String::fromUTF8 (u8"B（選択中）") : juce::String ("B (selected)");
    const auto header = chartFirstHeader (bounds, state, context, entries);
    bounds.removeFromTop (chart_first::headerHeight);
    // ALL keeps the existing editable drawings; its relocated control and short legend share the plot frame.
    auto allLegend = state.overlay.all
        ? bounds.removeFromTop (OverlaySwitch::height + 3).reduced (9.0f, 0.0f).toNearestInt()
        : juce::Rectangle<int> {};
    if (state.overlay.all) allLegend.removeFromRight (OverlaySwitch::widthFor (true, context) - OverlaySwitch::width - OverlaySwitch::gap + 7);
    auto chart = bounds.reduced (chart_first::plotInsetX, chart_first::plotInsetY);
    const auto font = chartFirstFont (context);
    auto playbackArea = header.now;
    auto targetRangeArea = juce::Rectangle<int> {};
    const bool playbackBelow = playbackArea.isEmpty() && header.playing.isNotEmpty();
    if (header.rangeOnSecondRow || playbackBelow)
    {
        // At 150% there is room for one extra row. Share it without covering the plot.
        auto second = chart.removeFromTop (16.0f).toNearestInt();
        if (header.rangeOnSecondRow)
        {
            targetRangeArea = second.removeFromLeft (legendItemExtra + referenceTextWidth (font, entries[2].text));
            second.removeFromLeft (6);
        }
        if (playbackBelow) playbackArea = second;
    }
    const auto ticks = chart.removeFromBottom (chart_first::frequencyRow);
    const auto* chosen = sources.chosen;
    AComparison contrast;
    if (chosen != nullptr && sources.aShown && ! state.overlay.all && state.aKirin->centersHz == chosen->centersHz)
        contrast = compareA (blauertVersus (state.aKirin->centersHz, state.aKirin->medianDb,
                                           chosen->centersHz, chosen->medianDb), 1, " dB", AWords::level, 'B');
    const auto note = sources.limit + (sources.limit.isNotEmpty() && sources.difference.isNotEmpty() ? "    " : "")
                    + sources.difference;
    const auto summaryArea = contrast.shown() || note.isNotEmpty() ? chart.removeFromBottom (chart_first::summaryRow).toNearestInt() : juce::Rectangle<int> {};
    const bool shape = state.overlay.all && state.overlay.drawing != reference_audition::BalanceOverlay::Drawing::lines;
    auto shapeLegend = juce::Rectangle<int> {};
    int meanWidth = 0;
    if (shape && entries.size() == 3)
    {
        meanWidth = legendItemExtra + referenceTextWidth (font, entries[1].text);
        const auto pairWidth = meanWidth + legendItemExtra + referenceTextWidth (font, entries[2].text);
        if (pairWidth <= header.other.getWidth()) shapeLegend = header.other;
        else if (pairWidth <= allLegend.getWidth()) shapeLegend = allLegend;
        else shapeLegend = chart.removeFromBottom (19.0f).toNearestInt();
    }
    const auto unmatched = paintBalancePlot (g, chart, state, sources, context, false);
    g.setFont (font);
    g.setColour (COL_NORMAL);
    text_style::drawEllipsized (g, "BALANCE", header.title, juce::Justification::centredLeft);
    const auto legend = [&] (const LegendEntry& entry, juce::Rectangle<int> area, juce::Colour words = COL_NORMAL)
    {
        g.setColour (entry.colour);
        g.fillRect (area.removeFromLeft (14).toFloat().withSizeKeepingCentre (14.0f, entry.thickness));
        area.removeFromLeft (4);
        g.setColour (words);
        text_style::drawEllipsized (g, entry.text, area.withTrimmedRight (entry.extra), juce::Justification::centredLeft);
    };
    legend (entries.front(), header.first, COL_FLORA_BR);
    auto other = header.other;
    if (entries.size() > 1 && ! state.overlay.all)
    {
        const auto width = legendItemExtra + referenceTextWidth (font, entries[1].text);
        legend (entries[1], other.removeFromLeft (juce::jmin (width, other.getWidth())), COL_SPECTRUM_DELTA_BR);
    }
    if (entries.size() > 2 && ! state.overlay.all && entries[2].text == targetRangeLegend)
        legend (entries[2], header.rangeOnSecondRow ? targetRangeArea : other);
    if (! shapeLegend.isEmpty())
    {
        legend (entries[1], shapeLegend.removeFromLeft (meanWidth));
        legend (entries[2], shapeLegend);
    }
    else if (state.overlay.all && ! shape && entries.size() > 1 && ! allLegend.isEmpty())
    {
        for (size_t index = 1; index < entries.size(); ++index)
        {
            const int width = legendItemExtra + referenceTextWidth (font, entries[index].text);
            const auto remain = entries.size() - index;
            const auto more = "+" + juce::String (static_cast<int> (remain));
            if (width + (remain > 1 ? 24 : 0) > allLegend.getWidth())
            {
                g.setColour (COL_TEXT_SECONDARY);
                text_style::drawEllipsized (g, more, allLegend, juce::Justification::centredLeft);
                break;
            }
            legend (entries[index], allLegend.removeFromLeft (width));
        }
    }
    g.setColour (COL_NORMAL);
    if (! playbackArea.isEmpty())
    {
        help::note (playbackArea, header.playing);
        text_style::drawEllipsized (g, header.playing, playbackArea, juce::Justification::centredRight);
    }
    if (note.isNotEmpty())
        text_style::drawEllipsized (g, note, summaryArea, juce::Justification::centredLeft);
    else if (contrast.shown())
    {
        const bool japanese = i18n::current() == i18n::Language::japanese;
        const juce::String comparison = contrast.same() ? i18n::tr (contrast.text)
            : japanese ? juce::String ("A") + juce::String::fromUTF8 (u8"がBより") + contrast.number + " dB"
                            + juce::String::fromUTF8 (contrast.word == "LOWER" ? u8"低い" : u8"高い")
                       : "A " + contrast.number + " dB " + (contrast.word == "LOWER" ? "below B" : "above B");
        const auto full = (japanese ? juce::String::fromUTF8 (u8"1 kHzのレベル（300–400 Hz・3–4 kHzに対して）：")
                                    : juce::String ("1 kHz level vs 300-400 Hz and 3-4 kHz: ")) + comparison;
        const auto brief = (japanese ? juce::String::fromUTF8 (u8"1 kHzのレベル：") : juce::String ("1 kHz level: ")) + comparison;
        help::note (summaryArea, full);
        text_style::drawEllipsized (g, referenceTextWidth (font, full) <= summaryArea.getWidth() ? full : brief,
                                   summaryArea, juce::Justification::centredLeft);
    }
    g.setColour (COL_NORMAL);
    constexpr std::pair<double, const char*> frequencyTicks[] {
        { 50.0, "50" }, { 100.0, "100" }, { 200.0, "200" }, { 500.0, "500" },
        { 1000.0, "1k" }, { 2000.0, "2k" }, { 5000.0, "5k" }, { 10000.0, "10k" }
    };
    for (const auto& tick : frequencyTicks)
    {
        const auto x = juce::roundToInt (xFor (tick.first, ticks));
        g.drawVerticalLine (x, ticks.getY(), ticks.getY() + 3.0f);
        text_style::drawEllipsized (g, tick.second, { x - 16, ticks.toNearestInt().getY() + 3, 32, 13 }, juce::Justification::centred);
    }
    // Preserve both genuine match notices; the ordinary frequency legend is now the actual axis.
    const juce::String match = balanceLevelText (state, unmatched);
    if (match != "20 Hz - 20 kHz")
    {
        g.setColour (unmatched ? COL_FLORA_BR : COL_NORMAL);
        text_style::drawEllipsized (g, match, chart.toNearestInt().removeFromTop (18).reduced (4, 0),
                                   juce::Justification::centredRight);
    }
    if (chosen == nullptr && sources.target == nullptr && ! sources.hasComparable && ! state.overlay.all)
    {
        paintChartNotice (g, chart.toNearestInt(), balanceEmptyParts (state));
    }
}
}
juce::Rectangle<int> referenceBalanceAWindowArea (juce::Rectangle<float> bounds, const State& state, presentation::Context context, bool chartFirst)
{
    const auto entries = legendEntries (balanceSources (state), state);
    const auto font = labelFont (context, typography::TextRole::legend, typography::Composition::visualization);
    if (chartFirst) return chartFirstHeader (bounds, state, context, entries).first;
    bounds.removeFromTop (26.0f);
    const auto legend = takeLegend (bounds, entries, font, state.overlay.all);
    return legend.withHeight (legendRowHeight).withWidth (juce::jmin (legend.getWidth(),
        legendItemExtra + referenceTextWidth (font, entries[0].text) + AWindowControl::arrowWidth));
}

void paintReferenceBalance (juce::Graphics& g, juce::Rectangle<float> bounds, const State& state,
                            presentation::Context context, bool chartFirst)
{
    surface_material::paintPanel (g, bounds, 0.72f);
    const bool shaped = state.overlay.all && state.overlay.drawing != reference_audition::BalanceOverlay::Drawing::lines;
    help::note (bounds, ! state.overlay.all ? help_text::balance : shaped ? help_text::balanceShape : help_text::balanceAll);
    if (chartFirst)
    {
        paintChartFirstBalance (g, bounds, state, context);
        return;
    }
    auto header = bounds.removeFromTop (26.0f).reduced (9.0f, 2.0f).toNearestInt();
    g.setColour (COL_NORMAL.withAlpha (0.92f));
    g.setFont (labelFont (context, typography::TextRole::metricLabel, typography::Composition::visualization));
    const auto titleFont = labelFont (context, typography::TextRole::metricLabel, typography::Composition::visualization);
    text_style::drawEllipsized (g, "BALANCE", header.removeFromLeft (juce::jmin (header.getWidth() / 3,
                                referenceTextWidth (titleFont, "BALANCE") + 12)), juce::Justification::centredLeft);
    header.removeFromRight (OverlaySwitch::widthFor (state.overlay.all, context) + 10);  // 描き方・ONE／ALL（REF が置く部品）
    const auto sources = balanceSources (state);
    const auto* chosen = sources.chosen;
    const auto entries = legendEntries (sources, state);
    const auto legendFont = labelFont (context, typography::TextRole::legend, typography::Composition::visualization);
    auto legend = takeLegend (bounds, entries, legendFont, state.overlay.all);
    auto chart = bounds.reduced (10.0f, 6.0f);
    const bool unmatched = paintBalancePlot (g, chart, state, sources, context);
    g.setColour (unmatched ? COL_FLORA : COL_TEXT_TERTIARY);
    g.setFont (labelFont (context, typography::TextRole::legend, typography::Composition::visualization));
    // ALL の描き方の切り替えで見出しに入らない時は、図の右上に（ALL は Blauert の読みを出さないので空いている）。
    const juce::String rangeText (balanceLevelText (state, unmatched));
    const bool headerFits = text_style::shownWidth (legendFont, rangeText) <= static_cast<float> (header.getWidth());
    text_style::drawEllipsized (g, rangeText, headerFits ? header : chart.toNearestInt().removeFromTop (16).reduced (4, 0),
                                juce::Justification::centredRight);
    if (chosen == nullptr && sources.target == nullptr && ! sources.hasComparable && ! state.overlay.all)
    {
        g.setColour (COL_TEXT_SECONDARY.withAlpha (0.92f));
        g.setFont (labelFont (context, typography::TextRole::status, typography::Composition::visualization));
        paintChartNotice (g, chart.toNearestInt(), balanceEmptyParts (state));
    }
    // 凡例：A の窓（金、右に窓を選ぶ矢印）・B の鳴らす部分（水色、「Bサビ 1:02-1:24」）・目標の範囲（薄い帯）。
    // ALL は A と、出している線の番号と名前（出した時の色）。
    g.setFont (labelFont (context, typography::TextRole::legend, typography::Composition::visualization));
    for (const auto& cell : legendCells (entries, legendFont, legend, state.overlay.all))
    {
        auto area = cell.area;
        if (cell.thickness > 0.0f)
        {
            g.setColour (cell.colour);
            g.fillRect (area.removeFromLeft (14).toFloat().withSizeKeepingCentre (14.0f, cell.thickness));
            area.removeFromLeft (4);
        }
        g.setColour (COL_TEXT_SECONDARY);
        text_style::drawEllipsized (g, cell.text, area, juce::Justification::centredLeft);
    }
}
