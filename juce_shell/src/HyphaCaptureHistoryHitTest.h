// 内部の実装の断片: HyphaCaptureHistoryPainter.cpp の中、namespace hypha::capture_history で取り込む。
// 指で指した所の区間（図・PRE→POST の帯・超えの印）。
std::optional<std::size_t> hitTest (juce::Rectangle<int> area,
                                    const std::vector<KirinMeterHistoryEntry>& history,
                                    juce::Point<float> position,
                                    double sampleRate, int headerExtra, const KirinMeterSession* deltaPost)
{
    if (history.empty())
        return std::nullopt;
    const auto layout = layoutFor (area, headerExtra);
    if (! layout.sharedPlot.contains (position))
        return std::nullopt;
    const auto axis = levelAxis (history, deltaPost);
    auto nearest = std::size_t { 0 };
    auto distance = std::numeric_limits<float>::max();
    for (std::size_t index = 0; index < history.size(); ++index)
    {
        if (deltaPost != nullptr && (! inWindow (axis, history[index], sampleRate)
            || ! std::isfinite (history[index].lufs_m.mean))) continue;
        const auto x = layout.sharedPlot.getX()
                     + static_cast<float> (normalizedHistoryX (
                           history, axis, history[index], index, sampleRate))
                       * layout.sharedPlot.getWidth();
        const auto candidate = std::abs (x - position.x);
        if (candidate < distance)
        {
            distance = candidate;
            nearest = index;
        }
    }
    constexpr auto maximumHoverDistance = 8.0f;
    return distance <= maximumHoverDistance
        ? std::optional<std::size_t> { nearest }
        : std::nullopt;
}

std::optional<std::size_t> hitTestChain (juce::Rectangle<int> area,
                                        const KirinChainSnapshot& snapshot,
                                        const std::vector<KirinChainPoint>& points,
                                        std::uint64_t axisEndObserved,
                                        juce::Point<float> position, int headerExtra)
{
    const auto layout = layoutFor (area, headerExtra);
    const auto view = chain_action::View { &snapshot, &points, axisEndObserved };
    if (! view.visible() || ! inChainBand (area, position, headerExtra))
        return std::nullopt;
    auto nearest = std::optional<std::size_t> {};
    auto distance = 8.0f;
    for (std::size_t at = 0; at < points.size(); ++at)
        if (const auto x = chain_action::xFor (layout.sharedPlot, view, points[at]))
        {
            const auto gap = std::abs (*x - position.x);
            if (gap <= distance) { nearest = at; distance = gap; }
        }
    return nearest;
}

std::optional<std::size_t> hitTestEvent (juce::Rectangle<int> area,
                                         const std::vector<KirinMeterHistoryEntry>& history,
                                         juce::Point<float> position,
                                         double sampleRate, int headerExtra)
{
    if (history.empty()) return std::nullopt;
    return true_peak::hitEvent (layoutFor (area, headerExtra).sharedPlot, history,
                                time_history::selectAxis (history),
                                analyseTruePeak (history, sampleRate), sampleRate, position);
}
