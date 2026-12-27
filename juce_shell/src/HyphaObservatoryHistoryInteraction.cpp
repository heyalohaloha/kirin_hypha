#include "HyphaObservatoryView.h"
#include "HyphaMetricReferenceText.h"
#include "HyphaTimeSnapshotPainter.h"
#include "HyphaIvoryVu.h"

#include "HyphaCaptureHistoryPainter.h"
#include "HyphaCaptureHistoryGeometry.h"
#include "HyphaChannelReadoutLayout.h"
#include "HyphaComparisonPresentation.h"
#include "HyphaTimeHistoryLayout.h"

namespace hypha::observatory
{
void View::mouseMove (const juce::MouseEvent& event)
{
    if (levelInspection.held()) return;
    if (selectedDomain == Domain::level && fullCockpit() && ! captureFrame
        && levelHistoryArea.toFloat().contains (event.position))
        levelHistoryPointer = event.position;
    else
        levelHistoryPointer.reset();
    refreshLevelHistoryHover();
}

const KirinMeterSession* View::levelHistoryMeter() const noexcept
{
    if (target() == ObservationTarget::delta && levelInspection.held())
        return levelInspection.packetFrameAvailable ? &levelInspection.packetFrame.meter : nullptr;
    return frameAvailable ? &observatoryFrame.meter : nullptr;
}

void View::refreshLevelHistoryHover()
{
    if (! levelHistoryFactsAvailable())
    {
        hoveredLevelHistoryIndex.reset();
        return;
    }
    if (levelInspection.held()) return;
    const auto chainVisible = chainSnapshotAvailable && chain_action::View {
        &chainSnapshot, &chainPoints, history.empty() ? 0u : history.back().last_observed_frames
    }.visible();
    const auto next = levelHistoryPointer.has_value()
        && ! (chainVisible && capture_history::inChainBand (levelHistoryArea, *levelHistoryPointer, levelSplit.headerExtra()))
        ? capture_history::hitTest (
              levelHistoryArea, history, *levelHistoryPointer,
              static_cast<double> (observatoryFrame.meter.sample_rate), levelSplit.headerExtra(),
              target() == ObservationTarget::delta ? levelHistoryMeter() : nullptr)
        : std::nullopt;
    if (next == hoveredLevelHistoryIndex)
        return;
    hoveredLevelHistoryIndex = next;
    if (! levelHistoryArea.isEmpty())
        repaint (levelHistoryArea);
}

void View::mouseExit (const juce::MouseEvent&)
{
    if (levelInspection.held()) return;
    if (! levelHistoryPointer.has_value() && ! hoveredLevelHistoryIndex.has_value())
        return;
    levelHistoryPointer.reset();
    hoveredLevelHistoryIndex.reset();
    if (! levelHistoryArea.isEmpty())
        repaint (levelHistoryArea);
}

void View::initializeLevelHistoryControls()
{
    for (auto* button : { &previousPeakButton, &nextPeakButton, &historyLiveButton, &historyCopyButton })
        addChildComponent (button);
    previousPeakButton.setComponentID ("history-previous-tp");
    nextPeakButton.setComponentID ("history-next-tp");
    historyLiveButton.setComponentID ("history-live");
    historyCopyButton.setComponentID ("history-copy");
    previousPeakButton.setTooltip ("Hold the previous TP > -1 dBTP event; measurement continues");
    nextPeakButton.setTooltip ("Hold the next TP > -1 dBTP event; measurement continues");
    historyLiveButton.setTooltip ("Resume scrolling history; measurement and session maxima are unchanged");
    historyCopyButton.setTooltip ("Copy TP window endpoint on the host clock (project or render clock, not guaranteed project time)");
    addChildComponent (levelSplit);
    levelSplit.onMoved = [this] { layoutLevelHistoryControls(); repaint (bodyArea); };
    previousPeakButton.onClick = [this] { selectLevelHistoryEvent (-1); };
    nextPeakButton.onClick = [this] { selectLevelHistoryEvent (1); };
    historyLiveButton.onClick = [this] { resumeLevelHistory(); };
    historyCopyButton.onClick = [this]
    {
        if (! levelInspection.held() || target() != ObservationTarget::absolute) return;
        juce::String copy;
        if (const auto* entry = levelInspection.selectedAbsolute())
            copy = history_inspection::positionText (*entry, levelInspection.sampleRate)
                + " | TP " + history_inspection::peakText (entry->true_peak.max)
                + " dBTP | host project/render clock; measured 100 ms endpoint, not exact peak or guaranteed project time";
        if (const auto* chain = levelInspection.selectedChain())
            copy += (copy.isEmpty() ? juce::String() : juce::String (" | "))
                + "CONTENT END " + juce::String (chain->endpoint)
                + " | 400 ms PRE M " + history_inspection::peakText (chain->pre_m)
                + " POST M " + history_inspection::peakText (chain->post_m)
                + " LUFS | PRE TP " + history_inspection::peakText (chain->pre_tp)
                + " POST TP " + history_inspection::peakText (chain->post_tp)
                + " dBTP | delta M " + history_inspection::peakText (chain->delta_m)
                + " LU delta TP " + history_inspection::peakText (chain->delta_tp)
                + " dB REL " + history_inspection::peakText (chain->relation) + " dB";
        if (copy.isEmpty()) return;
        juce::SystemClipboard::copyTextToClipboard (copy);
        if (onActionNotice) onActionNotice ("Copied");
    };
}

juce::Rectangle<int> View::levelHistoryBounds (juce::Rectangle<int> area) const
{
    area.removeFromTop (levelSplit.historyOffset());
    return area;
}

void View::layoutLevelHistoryControls()
{
    const bool visible = fullCockpit() && selectedDomain == Domain::level
        && ! captureFrame && ! hybridVuVisible() && ! recordDisplayShowing();
    auto area = bodyArea;
    if (target() == ObservationTarget::absolute)
        area.removeFromRight (channelStripWidth (presentationContext(),
            measurementOnlySurround ? (getWidth() >= 900 ? 230 : 190)
                                    : (getWidth() >= 900 ? 126 : 116)));
    levelSplit.setVisible (visible);
    levelSplit.setArea (area.getY(), area.getHeight() + footerTaken, getWidth() >= 900);
    const auto history = levelHistoryBounds (area);
    const auto ring = main_frame::insetFor (presentationContext()); // main_frame::inset() is only valid while painting
    const auto graph = history.reduced (2).reduced (ring, ring);
    auto controls = capture_history::headerFor (graph, levelSplit.headerExtra()).controls;
    for (auto* button : { &previousPeakButton, &nextPeakButton, &historyLiveButton, &historyCopyButton })
    {
        button->setPresentationContext (presentationContext());
        button->setVisible (visible);
        button->setBounds (controls.removeFromLeft (juce::jmin (capture_history::controlWidth, controls.getWidth())).reduced (1, 1));
    }
    // 取っ手は数字の面と図の枠の間。当たりは 24px。
    const auto line = history.getY() - (levelSplit.numbers() > 0 ? level_split::gap : level_split::gapWithoutNumbers) / 2;
    levelSplit.setBounds (area.getX(), juce::jmax (area.getY() - 8, line - level_split::Handle::hitHeight / 2),
                          area.getWidth(), level_split::Handle::hitHeight);
    levelSplit.setTitle (i18n::tr ("LEVEL layout"));
    levelSplit.setDescription (i18n::tr ("Drag to resize. Up/Down: four layouts. Double-click: Larger graph."));
    levelSplit.setTooltip (levelSplit.getDescription());
    levelSplit.toFront (false);
    updateLevelHistoryControls();
}

void View::updateLevelHistoryControls()
{
    if (! previousPeakButton.isVisible()) return;
    const auto& source = levelInspection.held() ? levelInspection.snapshot : history;
    const bool absolute = target() == ObservationTarget::absolute && cumulativeFactsAvailable()
        && ! source.empty() && source.back().measurement_epoch == observatoryFrame.meter.measurement_epoch
        && source.back().generation == observatoryFrame.meter.generation;
    // Greyed, a click says why (the facts are POST's, or nothing to step to or copy yet).
    const bool onPost = target() == ObservationTarget::absolute;
    const juce::String tpReason = onPost ? "No TP events yet" : "Select POST for TP events";
    unavailable::set (previousPeakButton, absolute && levelInspection.event (
        history, observatoryFrame.meter.sample_rate, -1).has_value(), absolute ? "No earlier TP over -1 dBTP" : tpReason);
    unavailable::set (nextPeakButton, absolute && levelInspection.event (
        history, observatoryFrame.meter.sample_rate, 1).has_value(), absolute ? "No later TP over -1 dBTP" : tpReason);
    // LIVE は「今へ戻る」釦。指で押さえた所（HOLD）がある時だけ出す。止まった事は足元の HOLD が言う。
    historyLiveButton.setVisible (previousPeakButton.isVisible() && levelInspection.held());
    unavailable::set (historyLiveButton, levelInspection.held(), "History is already live");
    unavailable::set (historyCopyButton, absolute && levelInspection.held(),
                      ! absolute ? (onPost ? "No history yet" : "Select POST to copy") : "Click the history to hold a point first");
}

void View::mouseDown (const juce::MouseEvent& event)
{
    if (selectedDomain != Domain::level || ! fullCockpit() || captureFrame
        || hybridVuVisible() || recordDisplayShowing() || ! levelHistoryFactsAvailable() || ! event.mods.isLeftButtonDown()) return;
    const auto& entries = levelInspection.held() ? levelInspection.snapshot : history;
    const auto* selectedChainSnapshot = levelInspection.held()
        ? &levelInspection.chainSnapshot : chainSnapshotAvailable ? &chainSnapshot : nullptr;
    const auto* selectedChainPoints = levelInspection.held()
        ? &levelInspection.chainPoints : chainSnapshotAvailable ? &chainPoints : nullptr;
    if (selectedChainSnapshot != nullptr && selectedChainPoints != nullptr && ! entries.empty())
        if (const auto chainHit = capture_history::hitTestChain (
                levelHistoryArea, *selectedChainSnapshot, *selectedChainPoints,
                entries.back().last_observed_frames, event.position, levelSplit.headerExtra()))
        {
            if (levelInspection.held()) levelInspection.selectChain (*chainHit);
            else levelInspection.pinChain (history, *chainHit, observatoryFrame.meter,
                                           chainSnapshot, chainPoints, &observatoryFrame, haveSessionCoverage ? &sessionCoverage : nullptr);
            updateLevelHistoryControls();
            repaint (levelHistoryArea);
            return;
        }
    if (selectedChainSnapshot != nullptr && selectedChainPoints != nullptr
        && chain_action::View { selectedChainSnapshot, selectedChainPoints,
             entries.empty() ? 0u : entries.back().last_observed_frames }.visible()
        && capture_history::inChainBand (levelHistoryArea, event.position, levelSplit.headerExtra()))
        return;
    const auto rate = levelInspection.held() ? levelInspection.sampleRate : observatoryFrame.meter.sample_rate;
    const auto extra = levelSplit.headerExtra();
    auto hit = target() == ObservationTarget::absolute
        ? capture_history::hitTestEvent (levelHistoryArea, entries, event.position, rate, extra) : std::nullopt;
    if (! hit) hit = capture_history::hitTest (levelHistoryArea, entries, event.position, rate, extra,
                                              target() == ObservationTarget::delta ? levelHistoryMeter() : nullptr);
    if (! hit) return;
    if (levelInspection.held()) levelInspection.select (*hit);
    else levelInspection.pin (history, *hit, observatoryFrame.meter,
        chainSnapshotAvailable ? &chainSnapshot : nullptr,
        chainSnapshotAvailable ? &chainPoints : nullptr, &observatoryFrame, haveSessionCoverage ? &sessionCoverage : nullptr);
    updateLevelHistoryControls();
    repaint (levelHistoryArea);
}

void View::selectLevelHistoryEvent (int direction)
{
    const auto at = levelInspection.event (history, observatoryFrame.meter.sample_rate, direction);
    if (! at) return;
    if (levelInspection.held()) levelInspection.select (*at);
    else levelInspection.pin (history, *at, observatoryFrame.meter,
        chainSnapshotAvailable ? &chainSnapshot : nullptr,
        chainSnapshotAvailable ? &chainPoints : nullptr, &observatoryFrame, haveSessionCoverage ? &sessionCoverage : nullptr);
    updateLevelHistoryControls();
    repaint (levelHistoryArea);
}

void View::resumeLevelHistory()
{
    levelInspection.clear();
    levelHistoryPointer.reset();
    hoveredLevelHistoryIndex.reset();
    updateLevelHistoryControls();
    repaint (levelHistoryArea);
}

juce::Rectangle<int> View::metricHelpArea (juce::Rectangle<int> area, level_metrics::Metric metric)
{
    if (metricHelpCount < metricHelpRegions.size())
        metricHelpRegions[metricHelpCount++] = { area, metric };
    return area;
}

juce::String View::metricHelpAt (juce::Point<int> point) const
{
    const auto& metric = metricSelection.frames.current();
    if (! captureFrame && hybridVuVisible() && metricFaceActive() && metric.face == metricSelection.face
        && metric_face::comparisonWaiting (metric)
        && hybrid_vu::needle_painter::faceBounds (getLocalBounds()).contains (point.toFloat()))
        return text_style::shownText (metric_face::comparisonWaitDetail);
    if (selectedDomain == Domain::space && ! hybridVuVisible() && ! captureFrame && bodyArea.contains (point))
        return "Stereo shape over 80 ms: vertical is shared sound, horizontal is difference. BAL and CORR use 3 s.";
    if (! captureFrame && ! hybridVuVisible() && (selectedDomain == Domain::level || selectedDomain == Domain::time))
        if (const auto reason = readoutReasons.at (point); reason.isNotEmpty())
            return text_style::shownText (reason);
    const bool difference = target() == ObservationTarget::delta;
    const juce::String side (difference ? "POST minus PRE. " : role == Role::pre ? "PRE. " : "POST. ");
    // TIME HISTORY: its legend values and the PSR row say what they are and how they are used.
    if (selectedDomain == Domain::time && ! externalAnalysisBodyActive && ! hybridVuVisible() && ! captureFrame
        && timeHistoryArea.contains (point))
    {
        return time_snapshot::helpAt (timeHistoryArea, timePresentation,
                                      presentationContext(), point);
    }
    if (selectedDomain != Domain::level || hybridVuVisible() || captureFrame) return {};
    for (std::size_t index = 0; index < metricHelpCount; ++index)
    {
        const auto& region = metricHelpRegions[index];
        if (! region.bounds.contains (point)) continue;
        auto help = side + level_metrics::scopeHelp (region.metric);
        if (! difference && (sessionSummaryPending() || settledPausedCoverage())
            && (region.metric == level_metrics::Metric::maximumTruePeak
                || region.metric == level_metrics::Metric::integrated
                || region.metric == level_metrics::Metric::loudnessRange
                || region.metric == level_metrics::Metric::plr))
            if (const auto scope = sessionSummaryScope(); scope.isNotEmpty()) help += " " + scope;
        if (! difference && experienceFamily() == ExperienceFamily::compactMeter && compactShowsMaximum
            && (region.metric == level_metrics::Metric::shortTerm || region.metric == level_metrics::Metric::crest))
            help += " Showing its maximum since the last Meter Session reset.";
        // LEVEL の PSR の欄の足元の説明は 1 行（323 px）に収める。SONG を含む長い説明は説明書の PSR の頁が持つ。
        if (! difference && region.metric == level_metrics::Metric::psr)
            help = side + "True Peak above loudness, last 3 s";
        return help;
    }
    // 線がまだ無い図では固定の操作を言わない。比較が止まっている間は「測定は続く」と言わない（見出しと食い違う）。
    if (fullCockpit() && levelHistoryArea.contains (point) && history.empty()) return {};
    if (fullCockpit() && levelHistoryArea.contains (point) && difference
        && (observatoryFrame.meter_stalled != 0 || observatoryFrame.comparison_state != KIRIN_COMPARISON_STATE_ACTIVE))
        return "Click to hold. HOST ~ is the window end on the host clock, not project time.";
    if (fullCockpit() && levelHistoryArea.contains (point))
        return "Click to hold; measurement continues. HOST ~ is the window endpoint on the host project/render clock, not guaranteed project time or the exact peak. LIVE resumes scrolling.";
    return {};
}

juce::String View::getTooltip()
{
    const auto pointer = getMouseXYRelative();
    const auto help = metricHelpAt (pointer);
    if (help.isNotEmpty()) return help;
    if (!captureFrame && hybridVuVisible() && vuPaintMaterial == meter_material::Material::ivory
        && hybrid_vu::ivory::railFace (getLocalBounds()).contains (pointer.toFloat()))
    {
        if (metricFaceActive())
        {
            const auto frame = metricSelection.frames.current();
            if (frame.face == metricSelection.face)
            {
                const auto song = metricSelection.referenceSong();
                if (song.isNotEmpty())
                    return juce::String (metric_needle::label (frame.face)) + " (" + metric_needle::unit (frame.face)
                        + ")  " + song;
            }
        }
        else if (luFace.active())
        {
            const auto song = luFace.referenceSong();
            if (song.isNotEmpty()) return song;
        }
    }
    return juce::SettableTooltipClient::getTooltip();
}

}
