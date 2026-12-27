// Internal implementation fragment: included at the original scope.
void View::paintLevelWithHistory (juce::Graphics& g, juce::Rectangle<int> area)
{
    const auto inspection = getWidth() >= 900;
    juce::Rectangle<int> channelStrips;
    if (target() == ObservationTarget::absolute)
        channelStrips = area.removeFromRight (channelStripWidth (
            presentationContext(), measurementOnlySurround ? (inspection ? 230 : 190)
                                                            : (inspection ? 126 : 116))).reduced (2);

    levelSplit.setArea (area.getY(), area.getHeight() + footerTaken, inspection);
    const auto historyArea = levelHistoryBounds (area);
    const auto form = levelSplit.form();
    levelHistoryArea = historyArea.reduced (2);
    const auto ring = main_frame::insetFor (presentationContext()); // the buttons are laid out with the same value
    levelHistoryArea.reduce (ring, ring); // LEVEL's main window, in its frame
    const auto headerExtra = levelSplit.headerExtra();
    if (form != level_split::Form::line)
        paintLevel (g, area.withHeight (levelSplit.numbers()), false);
    // 段 0 の数字は図の枠の中の上端。枠を描いた後に重ねる。
    const auto paintNumberLine = [&] {
        if (form == level_split::Form::line)
            paintLevel (g, capture_history::headerFor (levelHistoryArea, headerExtra).numbers, false); };
    const auto maximumMomentary = target() == ObservationTarget::absolute
                               && cumulativeFactsAvailable()
                               && std::isfinite (observatoryFrame.meter.max_lufs_m)
        ? juce::String ("MAX M ") + hypha::display_number::fixedAscii (observatoryFrame.meter.max_lufs_m, 1) + " LUFS"
        : juce::String();
    const auto held = levelInspection.held();
    if (! levelHistoryFactsAvailable())
    {
        static const std::vector<KirinMeterHistoryEntry> noVerifiedHistory;
        capture_history::paint (g, levelHistoryArea, noVerifiedHistory, true,
            static_cast<double> (observatoryFrame.meter.sample_rate), presentationContext(), std::nullopt,
            comparison_presentation::statusText (observatoryFrame.comparison_state, observatoryFrame.comparison_reason),
            nullptr, nullptr, nullptr, nullptr, nullptr, false, headerExtra, levelStopped());
        paintNumberLine();
        if (! channelStrips.isEmpty())
            paintChannelStrips (g, channelStrips); // 今の True Peak（L・R）はここで読む。
        return;
    }
    const bool delta = target() == ObservationTarget::delta;
    const auto waiting = delta && ! deltaFactsAvailable(); // past lines, no "now"
    // POST can advance under a stationary pointer without appending a pair.
    if (delta && ! held && ! captureFrame && levelHistoryPointer)
        hoveredLevelHistoryIndex = capture_history::hitTest (levelHistoryArea, history, *levelHistoryPointer,
            observatoryFrame.meter.sample_rate, headerExtra, levelHistoryMeter());
    capture_history::paint (g, levelHistoryArea, held ? levelInspection.snapshot : history,
                            delta,
                            held ? levelInspection.sampleRate : static_cast<double> (observatoryFrame.meter.sample_rate),
                            presentationContext(),
                            held ? levelInspection.index : captureFrame ? std::nullopt : hoveredLevelHistoryIndex,
                            held ? juce::String ("HOLD") : hoveredLevelHistoryIndex ? juce::String()
                                : waiting ? comparison_presentation::statusText (observatoryFrame.comparison_state,
                                                                                 observatoryFrame.comparison_reason)
                                          : maximumMomentary,
                            levelHistoryMeter(),
                            held && levelInspection.chainSnapshot.count > 0u
                                ? &levelInspection.chainSnapshot
                                : chainSnapshotAvailable && ! held ? &chainSnapshot : nullptr,
                            held && ! levelInspection.chainPoints.empty()
                                ? &levelInspection.chainPoints
                                : chainSnapshotAvailable && ! held ? &chainPoints : nullptr,
                            &chainGeometry,
                            held && ! levelInspection.index ? levelInspection.selectedChain() : nullptr,
                            // bypass 中は前の値を「NOW」の値として残さない。
                            ! held && ((! captureFrame && nowReadout.mask (delta)) || waiting
                                || (delta && ! std::isfinite (observatoryFrame.delta.lufs))
                                || (! captureFrame && frameAvailable && observatoryFrame.signal_state == KIRIN_SIGNAL_STATE_BYPASSED)),
                            headerExtra, levelStopped());
    paintNumberLine();
    if (! channelStrips.isEmpty())
        paintChannelStrips (g, channelStrips); // 今の True Peak（L・R）はここで読む。
}
