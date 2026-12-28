// Internal implementation fragment: included inside the anonymous namespace of HyphaObservatoryMetrics.cpp.
// 「図を大きく」の 1 段の帯と、段 0（図の枠の上端の 1〜2 行）。指標は 1 つも消さない。
struct LevelCell
{
    juce::String name, value, unit, note;
    bool have = false, major = false;
    level_metrics::Metric metric = level_metrics::Metric::momentary;
    bool warming = false; // 値の所が「準備中 N 秒」。秒が増えても他の項目が動かない幅を取る。
    juce::String lower;   // MAX TP が下限の間だけ。印は面の形と同じく単位「以上」か値の前の ≥ の 1 つ。
    bool compact = false; // 行で印を値の前へ寄せるのは小さい窓だけ。
    bool signedUnit = false; // 行で単位を消した M・S も、負の数の幅を取る。
};

// 帯の幅の割り。MAX TP は「dBTP 以上」が入る幅をいつも持つ（下限の間だけ広げると他が動くため）。
// 200% の窓（幅 600）は、どの欄も 11 px の字が入る幅に割る。
inline float stripWeight (const LevelCell& cell, bool wide, int width)
{
    if (! wide)
        return cell.metric == level_metrics::Metric::psr ? 78.0f : cell.major ? 59.0f
             : cell.metric == level_metrics::Metric::loudnessRange ? 61.0f // 「あと 60 秒」
             : cell.metric == level_metrics::Metric::maximumTruePeak ? 58.0f
             : cell.metric == level_metrics::Metric::truePeak ? 47.0f : 42.0f;
    if (width < 700 && cell.metric == level_metrics::Metric::psr) return 1.4f; // 多チャンネルの 300%：「SONG 13.5 dB」
    return cell.major || cell.metric == level_metrics::Metric::maximumTruePeak ? 1.45f : 1.0f;
}

using maximum_peak_display::boundWidth;
using maximum_peak_display::steadyBoundWidth;

inline void cellNumber (juce::Graphics& g, const LevelCell& cell, juce::Font font, bool prefix,
                        juce::Rectangle<float> area, juce::Justification place, int digits = 3)
{
    const auto wanted = steadyBoundWidth (font, cell.lower, prefix, digits);
    font = bounded_text::fitFont (font, area.getWidth(), wanted);
    g.setColour (COL_OBSERVATORY_VALUE);
    g.setFont (labelFont (font, font.getHeight()));
    maximum_peak_display::paintNumber (g, font, cell.value, cell.lower, prefix, area, place, digits);
}

inline float cellTextWidth (const juce::Font& font, const juce::String& text)
{
    return text.isEmpty() ? 0.0f : text_style::shownWidth (font, text);
}

// Zero is not always the widest digit in the face used for the countdown.
inline float warmingWidth (const juce::Font& font, const juce::String& text)
{
    const auto shown = text_style::shownText (text);
    const auto at = shown.indexOfAnyOf ("0123456789");
    if (at < 0) return cellTextWidth (font, text);
    auto end = at;
    while (juce::CharacterFunctions::isDigit (shown[end])) ++end;
    const auto face = requiresJapaneseGlyphs (shown) ? nativeTextFontLike (font) : font;
    return juce::jmax (face.getStringWidthFloat (shown), tabularTextWidth (face, shown.replaceSection (at, end - at, "00")));
}

// The width a reading may grow to, so the figures beside it, and its own decimal point, never move.
inline float steadyWidth (const juce::Font& font, const LevelCell& cell, int digits = 3)
{
    const auto shown = cellTextWidth (font, cell.value);
    return cell.warming ? shown
        : juce::jmax (shown, cellTextWidth (font, maximum_peak_display::steadyTemplate (cell.value, cell.unit, cell.signedUnit || cell.value.startsWithChar ('-') || cell.value.startsWithChar ('+'), digits)));
}

inline void cellText (juce::Graphics& g, const juce::String& text, juce::Font font, juce::Colour colour,
                      juce::Rectangle<float> area, juce::Justification place)
{
    if (text.isEmpty() || area.getWidth() < 1.0f) return;
    const auto wanted = cellTextWidth (font, text);
    font = bounded_text::fitFont (font, area.getWidth(), wanted);
    g.setColour (colour);
    g.setFont (labelFont (font, font.getHeight()));
    // Allow for rounding without moving the aligned edge or the decimal point.
    constexpr float pad = 0.01f;
    const auto shift = place.testFlags (juce::Justification::right) ? -pad
                     : place.testFlags (juce::Justification::left) ? pad : 0.0f;
    text_style::drawText (g, text, area.expanded (pad, 0.0f).translated (shift, 0.0f), place, false);
}

// A label and unit stay put while the number between them gains or loses a digit.
struct LevelInlineReading
{
    explicit LevelInlineReading (const juce::String& text)
    {
        const auto first = text.indexOfChar (' ');
        const auto last = text.indexOfChar (first + 1, ' ');
        label = text.substring (0, first + 1);
        value = text.substring (first + 1, last);
        unit = text.substring (last);
    }

    float width (const juce::Font& font) const
    {
        const auto widest = label == "SONG " ? juce::String ("-000.0") : juce::String::fromUTF8 (u8"−000.0");
        return font.getStringWidthFloat (label) + font.getStringWidthFloat (unit)
            + juce::jmax (tabularTextWidth (font, value), tabularTextWidth (font, widest));
    }

    void paint (juce::Graphics& g, const juce::Font& font, juce::Rectangle<float> box) const
    {
        text_style::drawMeasured (g, label, box.removeFromLeft (font.getStringWidthFloat (label)),
                                  font, juce::Justification::centredLeft);
        text_style::drawMeasured (g, unit, box.removeFromRight (font.getStringWidthFloat (unit)),
                                  font, juce::Justification::centredRight);
        drawTabularText (g, font, value, box, juce::Justification::centredRight);
    }

    juce::String label, value, unit;
};

// 帯: 名・値・単位の 3 段の面を 1 列に。M・S・I は広く大きい字。200% も同じ並びで、字と余白だけを詰める。
inline void paintLevelStrip (juce::Graphics& g, juce::Rectangle<int> area, const std::vector<LevelCell>& cells,
                             const std::vector<juce::Rectangle<int>>& places, ExperienceFamily family,
                             presentation::Context context, bool wide)
{
    juce::ignoreUnused (area);
    const float line = wide ? 18.0f : 15.0f, majorHeight = wide ? 36.0f : 17.0f, minorHeight = wide ? 22.0f : 13.5f;
    constexpr int digits = 2; // 普段の 2 桁の値を枠の中央に置く。3 桁ぶんを空けると右の縁へ寄る。
    const auto name = labelFont (labelFont (context, typography::TextRole::metricLabel, typography::Composition::facts), wide ? 15.0f : 11.0f);
    const auto number = monoFont (context, typography::TextRole::secondaryValue, typography::Composition::facts);
    // 測れないサンプルレートの欄は値も単位も無く、次にする事だけを出す。狭い窓で 1 行に入らない欄があれば、
    // 値の空いた所を使って、どの欄も同じ 2 行にする（字を切らない・欄ごとに形を変えない）。
    const auto reasonOnly = [] (const LevelCell& cell)
    { return ! cell.have && ! cell.warming && cell.unit.isEmpty() && cell.note.isNotEmpty(); };
    bool twoLines = false;
    for (std::size_t i = 0; i < cells.size(); ++i)
        twoLines = twoLines || (reasonOnly (cells[i])
            && cellTextWidth (name, cells[i].note) > static_cast<float> (places[i].getWidth() - (wide ? 8 : 4)));
    for (std::size_t i = 0; i < cells.size(); ++i)
    {
        const auto& cell = cells[i];
        drawPanel (g, places[i], family);
        auto inner = places[i].reduced (wide ? 4 : 2, wide ? 2 : 1).toFloat();
        cellText (g, cell.name, name, COL_TEXT_TERTIARY, inner.removeFromTop (line), juce::Justification::centred);
        const auto bottom = inner.removeFromBottom (line);
        if (twoLines && reasonOnly (cell))
        {
            cellText (g, "Try", name, COL_TEXT_TERTIARY, inner.removeFromBottom (line), juce::Justification::centred);
            cellText (g, "48 kHz", name, COL_TEXT_TERTIARY, bottom, juce::Justification::centred);
            continue;
        }
        auto note = cell.note.isEmpty() ? cell.unit
            : cell.metric == level_metrics::Metric::psr || cell.unit.isEmpty() ? cell.note : cell.unit + " " + i18n::tr (cell.note);
        // 狭い欄で単位と注が並ばない時は、注を切らず単位を省く（単位は左の同じ欄が出している）。
        if (note.length() > cell.note.length() && cell.note.isNotEmpty() && cellTextWidth (name, note) > bottom.getWidth())
            note = i18n::tr (cell.note);
        if (cell.lower.isNotEmpty())
        {
            const auto unit = labelFont (context, typography::TextRole::unit, typography::Composition::facts);
            const auto shown = maximum_peak_display::appearance (cell.unit, cell.lower, unit, wide ? bottom.getWidth() : 0.0f); // 200% は日英とも値の前の ≥
            g.setColour (COL_TEXT_TERTIARY);
            g.setFont (labelFont (unit, unit.getHeight()));
            maximum_peak_display::paintUnit (g, shown.unit, cell.lower, bottom, juce::Justification::centred);
            cellNumber (g, cell, labelFont (number, minorHeight), shown.prefix, inner, juce::Justification::centred, wide ? digits : 1);
            continue;
        }
        // LRA の準備中は残りの秒が読む値（数字の段・行と同じく値の色）。
        cellText (g, note, name, cell.warming ? COL_OBSERVATORY_VALUE : COL_TEXT_TERTIARY, bottom,
                  juce::Justification::centred);
        const auto base = labelFont (number, cell.major ? majorHeight : minorHeight);
        const auto valueFont = bounded_text::fitFont (base, inner.getWidth(), steadyWidth (base, cell, digits));
        cellText (g, cell.value, valueFont, cell.have ? COL_OBSERVATORY_VALUE : COL_MUTED,
                  maximum_peak_display::steadyArea (inner, cellTextWidth (valueFont, cell.value), steadyWidth (valueFont, cell, digits)),
                  juce::Justification::centred);
    }
}

// 名と値の元の高さが違うので、各欄に 11 px 分を残してから余りを配る。
inline std::vector<juce::Rectangle<int>> levelLinePlaces (juce::Rectangle<int> area, const std::vector<LevelCell>& cells,
                                                          presentation::Context context, bool paint, juce::Graphics& g)
{
    const auto name = labelFont (labelFont (context, typography::TextRole::metricLabel, typography::Composition::facts), 13.0f);
    const auto base = monoFont (context, typography::TextRole::secondaryValue, typography::Composition::facts);
    const auto number = [&] (const LevelCell& cell) { return labelFont (base, cell.major ? 16.5f : 14.0f); };
    struct Entry
    {
        juce::String unit;
        float label, value, unitWidth, note, height;
        static float scale (float h, float fraction) { return fraction + (1.0f - fraction) * 11.0f / h; }
        float width (float fraction) const
        {
            return (label + unitWidth + note) * scale (13.0f, fraction) + value * scale (height, fraction)
                + 3.0f + (unitWidth > 0.0f ? 3.0f : 0.0f) + (note > 0.0f ? 6.0f : 0.0f);
        }
    };
    std::vector<Entry> entries;
    entries.reserve (cells.size());
    for (const auto& cell : cells)
    {
        const auto unit = cell.lower.isNotEmpty() && ! cell.compact ? maximum_peak_display::lowerBoundUnit() : cell.unit;
        const auto face = number (cell);
        const auto value = cell.lower.isNotEmpty()
            ? steadyBoundWidth (face, cell.lower, cell.compact)
            : steadyWidth (face, cell);
        auto note = cell.warming ? warmingWidth (name, cell.note) : cellTextWidth (name, cell.note);
        if (cell.note.startsWith ("SONG ") && cell.note.containsChar ('.'))
            note = LevelInlineReading (cell.note).width (name);
        entries.push_back ({ unit, cellTextWidth (name, cell.name), value, cellTextWidth (name, unit), note, face.getHeight() });
    }
    const auto sum = [&] (std::size_t first, std::size_t end, float fraction) {
        float width = 0;
        for (auto i = first; i < end; ++i) width += entries[i].width (fraction);
        return width; };
    const auto count = cells.size();
    if (count == 0) return {};
    const auto fits = [&] { return sum (0, count, 0) + 6.0f * (count - 1) <= area.getWidth(); };
    if (! fits())
        for (std::size_t i = 1; i < count; ++i)
            if (entries[i - 1].unit == entries[i].unit)
            {
                entries[i - 1].unit.clear();
                entries[i - 1].unitWidth = 0;
            }
    const bool two = area.getHeight() >= 40 || ! fits();
    const auto split = two ? (count + 1) / 2 : count;
    std::vector<juce::Rectangle<int>> places;
    for (std::size_t begin = 0; begin < count; begin += split)
    {
        const auto end = std::min (count, begin + split);
        const auto line = area.withHeight (area.getHeight() / (two ? 2 : 1)).translated (0, begin == 0 ? 0 : area.getHeight() / 2);
        const auto gaps = static_cast<float> (end - begin - 1);
        const float floor = sum (begin, end, 0), full = sum (begin, end, 1);
        const float available = line.getWidth() - (floor + 10 * gaps <= line.getWidth() ? 10 : 6) * gaps;
        const float fraction = line.getHeight() <= 11 ? 0.0f
            : juce::jlimit (0.0f, 1.0f, (available - floor) / juce::jmax (0.01f, full - floor));
        const float gap = gaps > 0 ? (line.getWidth() - sum (begin, end, fraction)) / gaps : 0.0f;
        float at = static_cast<float> (line.getX());
        for (auto i = begin; i < end; ++i)
        {
            const auto& cell = cells[i];
            const auto& entry = entries[i];
            const auto start = at;
            const auto put = [&] (const juce::String& text, const juce::Font& font, float wanted, float space,
                                  juce::Colour colour, bool value = false) {
                if (text.isEmpty()) return;
                at += space;
                const float w = wanted * Entry::scale (font.getHeight(), fraction);
                const juce::Rectangle<float> box { at, float (line.getY()), w, float (line.getHeight()) };
                at += w;
                if (! paint) return;
                const auto face = bounded_text::fitFont (font, w, wanted);
                const auto place = value && cell.have && ! cell.warming ? juce::Justification::centredRight
                                                                        : juce::Justification::centredLeft;
                if (value && cell.lower.isNotEmpty())
                    cellNumber (g, cell, face, cell.compact, box, place);
                else if (text.startsWith ("SONG ") && text.containsChar ('.'))
                {
                    g.setColour (colour);
                    LevelInlineReading (text).paint (g, face, box);
                }
                else
                    cellText (g, text, face, colour, box, place); };
            put (cell.name, name, entry.label, 0, COL_TEXT_TERTIARY);
            put (cell.value, number (cell), entry.value, 3, cell.have ? COL_OBSERVATORY_VALUE : COL_MUTED, true);
            put (entry.unit, name, entry.unitWidth, 3, COL_TEXT_TERTIARY);
            put (cell.note, name, entry.note, 6, cell.warming ? COL_OBSERVATORY_VALUE : COL_TEXT_TERTIARY);
            places.push_back (juce::Rectangle<float> (start, float (line.getY()), at - start, float (line.getHeight())).toNearestInt());
            at += gap;
        }
    }
    return places;
}
