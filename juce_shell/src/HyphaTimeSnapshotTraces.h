#pragma once
// TIME の履歴の描き方（HyphaTimeSnapshotPainter.cpp の無名の名前空間の中で、xFor・yFor・Span の後に include する）。
// 主役は S の太い線と下の階調、M は薄い線、True Peak は上限を超えた所の小さい印。値は足さない。

// 本体は「どれかの値が使える・使えないが変わった所」で区切りを打つ（meter_history.rs）。
// その値が両側にあり、時刻も曲の位置も 1 刻みで続いていれば、線はつないでよい。
bool joins (const KirinTimeHistoryEntryV2& previous, const KirinTimeHistoryEntryV2& entry,
            unsigned index, std::uint32_t rate) noexcept
{
    if (connects (previous, entry, index)) return true;
    if (entry.epoch != previous.epoch || entry.generation != previous.generation
        || entry.run != previous.run || entry.clock != previous.clock
        || previous.valid_count[index] == 0u || entry.first_observed <= previous.last_observed) return false;
    const auto gap = entry.first_observed - previous.last_observed;
    return gap <= rate / 10u
        && entry.first_endpoint - previous.last_endpoint == static_cast<std::int64_t> (gap);
}

struct Runs
{
    std::vector<std::vector<juce::Point<float>>> runs;
    juce::Path ranges; // 1 点に複数の観測がある時の min〜max
};

Runs runsFor (const Presentation& presentation, const Component& component,
              juce::Rectangle<float> plot, Metric metric, Span span)
{
    Runs result;
    const auto index = rangeIndex (metric);
    if (plot.isEmpty() || index >= 5u) return result;
    const auto rate = presentation.packet().post_span.sample_rate;
    const KirinTimeHistoryEntryV2* previous = nullptr;
    for (const auto& entry : component.history)
    {
        const auto& range = entry.ranges[index];
        if (entry.valid_count[index] == 0u || ! std::isfinite (range.mean)
            || entry.first_observed < presentation.packet().range_start
            || entry.last_observed > presentation.historyCutoff (component))
        {
            previous = nullptr;
            continue;
        }
        const auto x = xFor (presentation, plot, entry.last_observed);
        if (previous == nullptr || ! joins (*previous, entry, index, rate))
            result.runs.emplace_back();
        result.runs.back().push_back ({ x, yFor (plot, span, range.mean) });
        if (entry.valid_count[index] > 1u && std::isfinite (range.min) && std::isfinite (range.max))
        {
            const auto top = yFor (plot, span, range.max);
            const auto bottom = yFor (plot, span, range.min);
            if (bottom > top) result.ranges.addRectangle (x - 0.5f, top, 1.0f, bottom - top);
        }
        previous = &entry;
    }
    return result;
}

// fill > 0: 線の下（difference の時は 0 の線まで）に薄い階調。
void stroke (juce::Graphics& g, const Runs& runs, juce::Rectangle<float> plot, juce::Colour ink,
             float width, float fill, float baseline)
{
    juce::Path line, area, lone;
    for (const auto& run : runs.runs)
    {
        if (run.size() == 1u)
        {
            lone.addEllipse (run.front().x - width * 0.6f, run.front().y - width * 0.6f, width * 1.2f, width * 1.2f);
            continue;
        }
        juce::Path one;
        one.startNewSubPath (run.front());
        monotone_curve::appendThrough (one, run);
        line.addPath (one);
        if (fill > 0.0f)
        {
            one.lineTo (run.back().x, baseline);
            one.lineTo (run.front().x, baseline);
            one.closeSubPath();
            area.addPath (one);
        }
    }
    if (fill > 0.0f)
    {
        juce::ColourGradient shade (ink.withAlpha (fill), 0.0f, plot.getY(),
                                    ink.withAlpha (0.02f), 0.0f, plot.getBottom(), false);
        g.setGradientFill (shade);
        g.fillPath (area);
    }
    g.setColour (ink.withMultipliedAlpha (0.16f));
    g.fillPath (runs.ranges);
    g.setColour (ink);
    g.fillPath (lone);
    g.strokePath (line, juce::PathStrokeType (width, juce::PathStrokeType::curved,
                                              juce::PathStrokeType::rounded));
}

// TIME の True Peak は直近 3 秒の最大（LUFS-S と同じ 3 秒。S との間が PSR）。1 回の観測は本体の PSR + S（丸める前の値）。
// 長い幅で 1 点に複数の観測がある時は、POST・PRE は 3 秒ぶんの True Peak の最大、差は PSR と S の平均の和。
// 出せない所は NaN（線を切る）。
std::vector<double> peaks3s (const Presentation& presentation, const Component& component)
{
    const auto tp = rangeIndex (Metric::truePeak), psr = rangeIndex (Metric::psr), s = rangeIndex (Metric::shortTerm);
    const bool delta = component.facts.current.target == KIRIN_TIME_DELTA;
    const auto window = 3u * std::uint64_t (presentation.packet().post_span.sample_rate);
    const auto& history = component.history;
    std::vector<double> peaks (history.size(), std::numeric_limits<double>::quiet_NaN());
    for (std::size_t i = 0; i < history.size(); ++i)
    {
        const auto& entry = history[i];
        if (entry.valid_count[s] == 0u || entry.valid_count[psr] == 0u
            || entry.first_observed < presentation.packet().range_start
            || entry.last_observed > presentation.historyCutoff (component)) continue;
        if (entry.valid_count[s] == entry.valid_count[psr] && (delta || entry.valid_count[s] == 1u))
        {
            peaks[i] = entry.ranges[psr].mean + entry.ranges[s].mean;
            continue;
        }
        if (delta) continue;
        double highest = -200.0;
        for (std::size_t j = i + 1; j-- > 0;)
        {
            const auto& before = history[j];
            if (before.run != entry.run || before.epoch != entry.epoch
                || (j != i && before.last_observed + window <= entry.last_observed)) break;
            if (before.valid_count[tp] != 0u && std::isfinite (before.ranges[tp].max))
                highest = std::max (highest, before.ranges[tp].max);
        }
        if (highest > -200.0) peaks[i] = highest;
    }
    return peaks;
}

// 今の値（上の数）も同じ式。
double peak3sNow (const Presentation& presentation, const Component& component, bool held)
{
    if (! held)
        return component.currentAvailable (Metric::psr) && component.currentAvailable (Metric::shortTerm)
            ? component.value (Metric::psr) + component.value (Metric::shortTerm)
            : std::numeric_limits<double>::quiet_NaN();
    // 止まった後は、線の最後の点と同じ値（M・S の残し方と同じく、窓の中の最後の行だけを見る）。
    const auto peaks = peaks3s (presentation, component);
    for (auto i = peaks.size(); i-- > 0;)
        if (component.history[i].first_observed >= presentation.packet().range_start
            && component.history[i].last_observed <= presentation.historyCutoff (component))
            return peaks[i];
    return std::numeric_limits<double>::quiet_NaN();
}

// True Peak が −1 dBTP を超えた、途切れない 1 区間（first と last は観測の時刻）。
struct Over { std::uint64_t first, last; double maximum; };

std::vector<Over> overSpans (const Presentation& presentation, const Component& component)
{
    std::vector<Over> spans;
    const auto index = rangeIndex (Metric::shortTerm);
    const auto rate = presentation.packet().post_span.sample_rate;
    const auto peaks = peaks3s (presentation, component);
    const KirinTimeHistoryEntryV2* previous = nullptr;
    for (std::size_t i = 0; i < peaks.size(); ++i)
    {
        const auto& entry = component.history[i];
        if (! std::isfinite (peaks[i]) || peaks[i] <= capture_history::true_peak::axisBottom)
        {
            previous = nullptr;
            continue;
        }
        if (previous != nullptr && joins (*previous, entry, index, rate))
        {
            spans.back().last = entry.last_observed;
            spans.back().maximum = std::max (spans.back().maximum, peaks[i]);
        }
        else
            spans.push_back ({ entry.last_observed, entry.last_observed, peaks[i] });
        previous = &entry;
    }
    return spans;
}

// True Peak の線は象牙色（水色は差だけの色）。
const juce::Colour truePeakInk { 0xffece6d6 };

// True Peak（直近 3 秒の最大）は切れ目の無い線で描き、値の無い所だけ切る。横 1 画素に入る点は最大を取る。
// 上限（−1 dBTP）を超え始めた所にだけ短い印を置く。3 秒の最大は 1 つの山を 3 秒持つので、超え始めが山の時刻で、
// その後まで塗ると帯が窓の大半に続く。
void truePeakTrace (juce::Graphics& g, const Presentation& presentation, const Component& component,
                    juce::Rectangle<float> plot, Span span, bool unitRow)
{
    const bool delta = component.facts.current.target == KIRIN_TIME_DELTA;
    const auto index = rangeIndex (Metric::shortTerm);
    const auto rate = presentation.packet().post_span.sample_rate;
    const auto y = [&] (double value) {
        return plot.getBottom() - static_cast<float> ((value - span.low) / (span.high - span.low)) * plot.getHeight(); };
    const auto limit = y (capture_history::true_peak::axisBottom);
    const auto peaks = peaks3s (presentation, component);
    std::vector<std::vector<juce::Point<float>>> runs;
    const KirinTimeHistoryEntryV2* previous = nullptr;
    for (std::size_t i = 0; i < peaks.size(); ++i)
    {
        const auto& entry = component.history[i];
        if (! std::isfinite (peaks[i]))
        {
            previous = nullptr;
            continue;
        }
        const juce::Point<float> point { xFor (presentation, plot, entry.last_observed), y (peaks[i]) };
        if (previous == nullptr || ! joins (*previous, entry, index, rate))
            runs.push_back ({ point });
        else if (std::floor (runs.back().back().x) == std::floor (point.x))
            runs.back().back().y = std::min (runs.back().back().y, point.y);
        else
            runs.back().push_back (point);
        previous = &entry;
    }
    juce::Path line;
    juce::Path marks; // 上限を超え始めた所の上向きの三角（LEVEL の TRUE PEAK の ▲ と同じ形）。
    float markEnd = -100.0f;
    for (const auto& run : runs)
        for (std::size_t i = 0; i < run.size(); ++i)
        {
            if (run[i].y >= limit || (i > 0 && run[i - 1].y < limit)) continue;
            if (i == 0 && &run == &runs.front()) continue; // 最初の点は窓の左端で、超え始めではない
            auto end = i;
            while (end + 1 < run.size() && run[end + 1].y < limit) ++end;
            if (run[i].x < markEnd + 6.0f) continue; // 近い印は 1 つにする（点の列にしない）
            marks.addTriangle (run[i].x, limit - 9.0f, run[i].x + 5.0f, limit - 1.0f, run[i].x - 5.0f, limit - 1.0f);
            markEnd = run[i].x + 5.0f;
        }
    for (const auto& run : runs)
    {
        if (run.size() == 1u)
        {
            line.addLineSegment ({ run.front().x - 0.75f, run.front().y, run.front().x + 0.75f, run.front().y }, 0.1f);
            continue;
        }
        // 直近 3 秒の最大は階段の形。平らな所の途中の点を省いて直線でつなぐ
        // （曲線の補間と丸い継ぎ目では 1 回の描画が 10 ms を超えた）。
        line.startNewSubPath (run.front());
        float kept = run.front().y;
        for (std::size_t i = 1; i < run.size(); ++i)
            if (i + 1 == run.size() || std::abs (run[i].y - kept) >= 0.25f || std::abs (run[i + 1].y - kept) >= 0.25f)
            {
                line.lineTo (run[i]);
                kept = run[i].y;
            }
    }
    const juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (plot.expanded (1.0f).getSmallestIntegerContainer());
    if (! delta)
    {
        g.setColour (truePeakInk.withAlpha (0.36f));
        // 図の上の左右には目盛の単位（LUFS・dBTP）がある。線が同じ高さに来る時は、その間だけに引く。
        const auto gap = unitRow && limit < plot.getY() + 20.0f ? 44.0f : 0.0f;
        g.fillRect (plot.getX() + gap, limit - 0.5f, plot.getWidth() - 2.0f * gap, 1.0f);
    }
    // 線の色はどこでも同じ。超えた事は超え始めの短い印で示す。
    g.setColour (truePeakInk.withAlpha (0.72f));
    g.strokePath (line, juce::PathStrokeType (1.5f, juce::PathStrokeType::beveled, juce::PathStrokeType::butt));
    if (delta) return;
    g.setColour (COL_FLORA_BR);
    g.fillPath (marks);
}

// PRE は灰ベージュ、POST は金、POST − PRE は水色。
juce::Colour inkFor (std::uint8_t target) noexcept
{
    return target == KIRIN_TIME_DELTA ? COL_SPECTRUM_DELTA
         : target == KIRIN_TIME_PRE ? COL_SPECTRUM_PRE : COL_SPECTRUM_POST;
}

void mainTraces (juce::Graphics& g, const Presentation& presentation, const Component& component,
                 juce::Rectangle<float> plot, bool showMomentary, Span span, bool compact)
{
    const auto target = component.facts.current.target;
    const bool delta = target == KIRIN_TIME_DELTA;
    const auto ink = inkFor (target);
    const auto baseline = delta ? yFor (plot, span, 0.0) : plot.getBottom();
    truePeakTrace (g, presentation, component, plot, span, ! compact);
    const auto shortTerm = runsFor (presentation, component, plot, Metric::shortTerm, span);
    if (showMomentary)
        stroke (g, runsFor (presentation, component, plot, Metric::momentary, span), plot,
                ink.withAlpha (0.42f), 1.0f, 0.0f, baseline);
    stroke (g, shortTerm, plot, ink, compact ? 2.0f : 2.4f, delta ? 0.20f : 0.26f, baseline);
}
