#pragma once
// Included inside plot (SignalResultPainter.cpp): the readings of the chosen point beside a
// frequency curve, and their keys under it.
struct PointWords
{
    bool linear {}, stems {};
    double factor { 1. };
    juce::String unit, deltaUnit, xUnit;
};
inline void paintPointReadings (juce::Graphics& g, const presentation::Context& c, const ResultSeries& s,
                                const MeasureLayout& layout, const PointWords& words)
{
    const auto& p = s.bins[s.focus];
    // A series of one number (the transfer POST / PRE, or one value) has one card under its own name.
    const bool single = ! isPairedSeries (s) && std::none_of (s.bins.begin(), s.bins.end(),
        [] (const SampleBin& row) { return row.pre || row.delta; });
    const bool ratio = single && isTransferSeries (s);
    const auto read = [&] (const std::optional<double>& v, bool delta) {
        if (! plottableBin (p, words.linear, words.stems) || ! validValue (v)) return juce::String::fromUTF8 (u8"—");
        const auto shownValue = *v * words.factor;
        return (delta || (ratio && s.metric == Metric::responseDb)
                    ? display_number::signedFixed (shownValue, 3) : number (shownValue, 3))
             + " " + (delta ? words.deltaUnit : words.unit);
    };
    auto foot = layout.controls;
    // The readings belong to one chosen point: say which, above them.
    auto readings = layout;
    const auto places = std::abs (p.x) >= 1000.0 ? 0 : 2;
    const auto where = readings.rail.removeFromTop (24);
    if (inRange (p, words.linear))
    {
        const auto at = number (p.x, places) + words.xUnit;
        faceLabel (g, c, i18n::current() == i18n::Language::japanese ? at + juce::String::fromUTF8 (u8" の値") : "at " + at,
                   where, gold, 13, juce::Justification::centred);
    }
    const auto present = [&] (int index, auto field, const juce::String& name, juce::Colour colour, float thickness) {
        std::vector<float> trend;
        trend.reserve (s.bins.size());
        for (const auto& row : s.bins)
            trend.push_back (plottableBin (row, words.linear, words.stems) && validValue (row.*field)
                           ? float (*(row.*field)) : std::numeric_limits<float>::quiet_NaN());
        card (g, c, readings.row (single ? 0 : index, 3),
              index == 2 ? juce::String::fromUTF8 (u8"Δ POST − PRE") : name, read (p.*field, index == 2), trend);
        if (std::none_of (trend.begin(), trend.end(), [] (float v) { return std::isfinite (v); })) return;
        // 狭い板では線の見本と凡例の間を詰め、右の読み値（周波数など）の場所を残す。
        const bool narrow = layout.controls.getWidth() < 320;
        // 一番狭い板は線の見本を省く（色が役を言う）。
        const auto key = foot.removeFromLeft (single ? (narrow ? 84 : 120) : narrow ? (index == 2 ? 14 : index == 1 ? 40 : 32) : 80);
        const auto y = float (key.getCentreY());
        if (! narrow) line (g, { float (key.getX()), y }, { float (key.getX() + 21), y }, colour, thickness);
        faceLabel (g, c, name, narrow ? key : key.withTrimmedLeft (26), colour, 13);
    };
    if (single)
        present (1, &SampleBin::post, ratio ? juce::String ("POST / PRE") : i18n::tr ("Value"), gold, 2.f);
    else
    {
        present (0, &SampleBin::pre, "PRE", pre, 1.25f);
        present (1, &SampleBin::post, "POST", gold, 2.f);
        present (2, &SampleBin::delta, juce::String::fromUTF8 (u8"Δ"), cyan, 1.4f);
    }
    if (! inRange (p, words.linear))
        label (g, c, (p.missingReason.isNotEmpty() ? p.missingReason : juce::String ("NO QUALIFIED RESPONSE")), foot, muted, 14);
}
