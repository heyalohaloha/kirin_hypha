#pragma once
// LEVEL の M の履歴の線。HyphaCaptureHistoryPainter.cpp の無名 namespace の中でだけ読み込む。
// 1 点ずつ結ぶと拍の上下で櫛の形に潰れる幅の時は、まとまりごとの最小〜最大を薄い塗り、
// まとまりのエネルギー平均を 1 本の滑らかな線にする（使うのは測った点だけ。補間で点は足さない）。
void paintPath (juce::Graphics& g,
                juce::Rectangle<float> plot,
                const std::vector<KirinMeterHistoryEntry>& history,
                const time_history::HistoryAxis& axis,
                LoudnessAxis scale,
                juce::Colour colour,
                float alpha,
                float width,
                double sampleRate, bool showEndpoint)
{
    constexpr float columnWidth = 18.0f; // 論理 px。これより細かい上下は幅の塗りで見せる。
    const auto pointsPerColumn = history.size() < 2 ? std::size_t { 1 }
        : static_cast<std::size_t> (std::ceil (columnWidth * static_cast<float> (history.size())
                                                / juce::jmax (1.0f, plot.getWidth())));
    // まとまりは測定位置で区切る（流れても中身が入れ替わらず、ちらつかない）。
    const auto columnSamples = static_cast<std::uint64_t> (juce::jmax (1.0, sampleRate / 10.0))
                             * pointsPerColumn;
    const bool delta = scale.delta;
    const auto base = delta ? yForLoudness (plot, 0.0, scale) : plot.getBottom();
    juce::Path path, under, spread, crest;
    std::vector<juce::Point<float>> line, high, low; // 切れ目までの点
    double sumX = 0.0, sum = 0.0, maximum = 0.0, minimum = 0.0;
    std::size_t count = 0;
    std::uint64_t column = 0, previousGeneration = 0, previousRun = 0;
    juce::Point<float> endpoint;
    bool haveEndpoint = false;
    const auto closeColumn = [&] {
        if (count == 0) return;
        const auto x = static_cast<float> (sumX / static_cast<double> (count));
        const auto mean = pointsPerColumn < 3 || delta ? sum / static_cast<double> (count)
            : 10.0 * std::log10 (sum / static_cast<double> (count));
        line.push_back ({ x, yForLoudness (plot, mean, scale) });
        high.push_back ({ x, yForLoudness (plot, maximum, scale) });
        low.push_back ({ x, yForLoudness (plot, minimum, scale) });
        count = 0; sumX = sum = 0.0; };
    const auto closeRun = [&] {
        closeColumn();
        if (line.empty()) return;
        // 区間の終点は最後に測った値そのもので終わる。
        if (haveEndpoint && endpoint.x > line.back().x + 1.0f)
        {
            line.push_back (endpoint);
            high.push_back ({ endpoint.x, std::min (endpoint.y, high.back().y) });
            low.push_back ({ endpoint.x, std::max (endpoint.y, low.back().y) });
        }
        path.startNewSubPath (line.front());
        monotone_curve::appendThrough (path, line);
        under.startNewSubPath (line.front().x, base);
        under.lineTo (line.front());
        monotone_curve::appendThrough (under, line);
        under.lineTo (line.back().x, base);
        under.closeSubPath();
        if (pointsPerColumn >= 3 && high.size() > 1)
        {
            spread.startNewSubPath (high.front());
            monotone_curve::appendThrough (spread, high);
            crest.startNewSubPath (high.front());
            monotone_curve::appendThrough (crest, high);
            std::reverse (low.begin(), low.end());
            spread.lineTo (low.front());
            monotone_curve::appendThrough (spread, low);
            spread.closeSubPath();
        }
        line.clear(); high.clear(); low.clear(); };
    for (std::size_t index = 0; index < history.size(); ++index)
    {
        const auto& entry = history[index];
        const auto value = static_cast<double> (entry.lufs_m.mean);
        if (! std::isfinite (value) || (delta && ! inWindow (axis, entry, sampleRate)))
        {
            closeRun();
            haveEndpoint = false;
            continue;
        }
        if (haveEndpoint)
        {
            const auto previous = history[index - 1].last_observed_frames;
            const bool gap = delta && entry.resolution == KIRIN_METER_HISTORY_10_HZ
                && entry.first_observed_frames > previous
                && static_cast<double> (entry.first_observed_frames - previous) > std::round (sampleRate / 10.0);
            if (gap || entry.generation != previousGeneration || entry.run_id != previousRun)
                closeRun();
        }
        const auto at = entry.last_observed_frames / juce::jmax<std::uint64_t> (1, columnSamples);
        if (count > 0 && (at != column || pointsPerColumn < 3))
            closeColumn();
        column = at;
        const auto x = plot.getX()
                     + static_cast<float> (normalizedHistoryX (
                           history, axis, entry, index, sampleRate)) * plot.getWidth();
        if (count == 0) { maximum = minimum = value; }
        maximum = std::max (maximum, value); minimum = std::min (minimum, value);
        sum += pointsPerColumn < 3 || delta ? value : std::pow (10.0, value / 10.0);
        sumX += x; ++count;
        endpoint = { x, yForLoudness (plot, value, scale) };
        haveEndpoint = true;
        previousGeneration = entry.generation;
        previousRun = entry.run_id;
    }
    closeRun();
    g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.20f), 0.0f, path.getBounds().getY(),
                                             colour.withAlpha (0.02f), 0.0f, plot.getBottom(), false));
    g.fillPath (under);
    g.setColour (colour.withAlpha (0.10f));
    g.fillPath (spread);
    g.setColour (colour.withAlpha (0.42f));
    g.strokePath (crest, juce::PathStrokeType (0.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (colour.withAlpha (alpha * 0.14f));
    g.strokePath (path, juce::PathStrokeType (width * 4.0f,
                                               juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
    g.setColour (colour.withAlpha (alpha));
    g.strokePath (path, juce::PathStrokeType (width,
                                               juce::PathStrokeType::curved,
                                               juce::PathStrokeType::rounded));
    if (haveEndpoint && showEndpoint)
    {
        g.setColour (COL_LED_BLUE.withAlpha (0.18f));
        g.fillEllipse (endpoint.x - 5.0f, endpoint.y - 5.0f, 10.0f, 10.0f);
        g.setColour (COL_LED_BLUE);
        g.fillEllipse (endpoint.x - 1.6f, endpoint.y - 1.6f, 3.2f, 3.2f);
    }
}
