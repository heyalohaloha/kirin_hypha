#include "HyphaReferenceComponent.h"
#include "HyphaReferenceEmptySetNotice.h"
#include "HyphaReferenceChartFirstGeometry.h"

#include "HyphaMainFrame.h"
#include "HyphaReferenceBalance.h"
#include "HyphaReferenceCompactBalance.h"
#include "HyphaReferenceVisuals.h"
#include "HyphaTextStyle.h"
#include "HyphaTheme.h"

namespace hypha::reference_ui
{
bool Component::keepPanelStatus (juce::Rectangle<int> area) const
{
    if (statusInFooter()) return false;
    if (presentationContext.logicalWidth > 300 && presentationContext.logicalWidth < 450
        && current.separateComparisons && current.comparisonSlot == 3 && ! guideShown
        && area.getHeight() - statusRowHeight() < compactBalanceMinimumHeight && ! statusRowHasControls()
        && (referenceStatusLine (current, false).kind == StatusKind::ready
            || (current.referenceStep == SourceStep::playDaw && current.preparationOverdue.isEmpty()
                && current.publicationReturn == 0 && ! current.kirinOsRequest
                && current.pendingAudition.stage == reference_audition::PendingAuditionView::Stage::none))
        && ! emptySongSetShown (current) && ! current.targets.measuring && current.targets.issue.isEmpty() && current.publicationIssue.isEmpty()
        && current.peakShortfallDb <= 0.05 && std::abs (current.rangeShortfallDb) <= 0.5
        && current.heldAttenuationDb >= -0.05 && current.status != "LOW DISK SPACE / REFERENCE AVAILABLE"
        && current.status != "TEMPORARY STORAGE UNAVAILABLE / REFERENCE AVAILABLE") return false;
    return true;
}

bool Component::showCheckPurpose (juce::Rectangle<int> area) const noexcept
{
    if (! presentationContext.referenceCheck || presentationContext.referenceCompact) return false;
    if (guideShown && ! detailedLayout()) return false;
    if (detailedLayout() && current.cueKirin && ! current.viewBindings.empty()
        && current.viewBindings.front().startsWith ("spectrum_")) return false;
    if (presentationContext.density == observatory::Density::observatory)
    {
        // A split approval still gets the extra height rather than shrinking its C chart.
        if (actionButton.isVisible() && statusRowHeight() > 24) return false;
        const auto chartFloor = listeningCheck() ? 20 : 96 + 2 * main_frame::insetFor (presentationContext);
        // Give the configured-playback line priority over optional spectrum bands.
        return area.getHeight() >= checkPurposeRowHeight() + panelGap() + (keepPanelStatus (area) ? statusRowHeight() : 0) + chartFloor;
    }
    if (standardCheckChart() && ! listeningCheck() && ! current.viewBindings.empty())
        return area.getHeight() >= checkPurposeRowHeight() + panelGap() + (keepPanelStatus (area) ? statusRowHeight() : 0)
            + checkFooterHeight() + 96 + 2 * main_frame::insetFor (presentationContext);
    const bool compactSpectrum = ! detailedLayout() && ! current.viewBindings.empty()
        && current.viewBindings.front().startsWith ("spectrum_");
    if (! compactSpectrum) return true;
    const int inPanelStatus = keepPanelStatus (area) ? statusRowHeight() : 0;
    // The 20 px purpose row yields before the 18 px bands and the 20 px minimum metric boxes.
    return area.getHeight() >= 20 + panelGap() + inPanelStatus + 18 + 20;
}

int Component::observationTopGap (juce::Rectangle<int> area) const noexcept
{
    if (presentationContext.referenceCheck && presentationContext.logicalWidth == 600
        && presentationContext.density == observatory::Density::observatory
        && detailedLayout() && ! guideShown && ! isBlindSession (current.blindPhase)
        && ! detailsOpen && ! listeningCheck() && ! current.viewBindings.empty())
        return 0; // The full frame bevel remains between the controls and the chart.
    const auto gap = panelGap();
    if (presentationContext.referenceCheck && presentationContext.density == observatory::Density::focused
        && ! detailedLayout() && ! guideShown && ! comparisonView.isVisible() && ! listeningCheck())
    {
        // Give the compact metric labels 12 px before spending the remaining room on the gap.
        // The purpose text and status strip retain their own rows.
        const auto status = keepPanelStatus (area) ? statusRowHeight() : 0;
        return juce::jlimit (0, gap, area.getHeight() - status - 12);
    }
    return gap;
}

void Component::resized()
{
    // Its state is refreshed with every meter frame, also behind VU and the other pages. The layout waits until it is shown.
    if (getParentComponent() != nullptr && ! isVisible()) return;
    const bool chartFirst = chartFirstB();
    if (targetBar.isVisible() && ! chartFirst)
    {
        targetBar.setInterceptsMouseClicks (true, true);
        targetBar.setBounds (getLocalBounds().reduced (6, shortPanel() ? 3 : 6).removeFromBottom (targetBar.rowHeight()));
    }
    const int width = presentationContext.logicalWidth;
    const int comparisonWidth = chartFirst ? chart_first::roleWidth (width) : comparisonButtonWidth();
    auto area = panelArea();
    if (denseStatusCChart()) area = area.expanded (0, 2);
    auto header = area.removeFromTop (chartFirst ? chart_first::firstHeight (width) : panelHeaderHeight());
    connectionStatus.setBounds (getWidth() - comparisonWidth * (current.separateComparisons ? 4 : 2) - 42,
                                chartFirst ? header.getCentreY() - 9 : 6, 24, 18);
    juce::Rectangle<int> chartControlRow;
    const auto place = [this, &header, chartFirst] (juce::Component& button, int buttonWidth)
    {
        auto bounds = header.removeFromRight (buttonWidth);
        if (chartFirst) button.setBounds (bounds);
        else if ((presentationContext.referenceCheck || versionSharedRail()) && detailedLayout()) button.setBounds (bounds.withSizeKeepingCentre (
            buttonWidth, presentationContext.density == observatory::Density::observatory ? 24 : 28));
        else button.setBounds (bounds.reduced (0, shortPanel() ? 1 : 4));
        header.removeFromRight (3);
    };
    const bool blindSession = isBlindSession (current.blindPhase);
    // A B C V（左から）。右から V・C・B・A の順に置く。始めた VERSION BLIND の操作は、エディターが窓全体に出す
    // PRE/POST Blind と同じ画面にある（HyphaVersionBlindScreen.h）。
    place (bButton, comparisonWidth);
    if (current.separateComparisons) { place (cButton, comparisonWidth); place (refButton, comparisonWidth); }
    place (aButton, comparisonWidth);
    if (presentationContext.referenceCompact && presentationContext.referenceCheck && ! blindSession)
    {
        matchButton.setBounds (header.removeFromLeft (52).reduced (0, 1)); header.removeFromLeft (4);
        detailsButton.setBounds (header.removeFromLeft (60).reduced (0, 1));
    }
    if (! versionPage() && blindButton.getParentComponent() != &statusStrip) statusStrip.addChildComponent (blindButton);
    // 2026-10-04：300% の B・C・V では選択欄を A・B・C・V のボタンと同じ段の左に置く（曲名の見出しは選択欄と同じなので出さない）。
    auto selectors = header.withRight (juce::jmin (header.getRight(), connectionStatus.getX() - 10));
    if (guideShown && targetBar.isVisible() && ! current.libraryReceived) {} // Leave the initial guide clear.
    else if (checkPage() || versionPage()) layoutCheckPage (area, selectors);  // C・V の画面（HyphaReferenceCheckPage.cpp）
    else if (chartFirst)
    {
        const auto setWidth = width >= 900 ? 230 : chart_first::compactChart (width) ? 76 : chart_first::firstChoiceWidth;
        songSetBox.setBounds (selectors.removeFromLeft (juce::jmin (setWidth, selectors.getWidth() / 2)));
        selectors.removeFromLeft (chart_first::rowGap);
        songBox.setBounds (selectors);
        area.removeFromTop (chart_first::controlsGapFor (width));
        chartControlRow = area.removeFromTop (chart_first::secondHeight);
        auto modes = chartControlRow;
        modes.removeFromLeft (chart_first::targetWidth (width) + chart_first::rowGap);
        layoutPlayback (modes);
        if (targetBar.isVisible())
        {
            const int height = chart_first::secondHeight;
            const int detailsWidth = chart_first::detailsWidth (width);
            const auto expandedHeight = targetBar.isExpanded() ? height : 0;
            auto target = chartControlRow.withHeight (height + expandedHeight);
            auto left = target.withZeroOrigin().withWidth (chart_first::targetWidth (width)).withHeight (height);
            auto right = target.withZeroOrigin().removeFromTop (height).removeFromRight (detailsWidth);
            targetBar.setInterceptsMouseClicks (false, true);
            targetBar.setBounds (target);
            targetBar.setChartFirstSlots (left, right);
            area.removeFromTop (expandedHeight);
        }
    }
    else if (rolePage() && current.comparisonSlot == 3)
    {
        // B の画面：B SET と曲。V・C の選択欄と Preset・Cue は B では出さない。
        songSetBox.setBounds (selectors.removeFromLeft ((selectors.getWidth() - 8) / 2).removeFromBottom (25));
        selectors.removeFromLeft (8);
        songBox.setBounds (selectors.removeFromBottom (25));
        versionBox.setBounds (songSetBox.getBounds()); checkBox.setBounds (songBox.getBounds());
        if (playbackButtons[1].isVisible())  // 流し方とずらしの段（曲の一覧と BALANCE の上）
        { area.removeFromTop (panelGap()); layoutPlayback (area.removeFromTop (26)); }
    }
    else if (presentationContext.referenceCheck && ! checkPage() && ! blindSession
        && (! detailedLayout() || presentationContext.density == observatory::Density::observatory))
    {
        if (detailedLayout())
        {
            auto row = selectors;
            // The muted SET caption now sits inside the picker.
            const auto height = 24;
            const auto setWidth = juce::jmin (154, (row.getWidth() - 6) / 2);
            presetBox.setBounds (row.removeFromLeft (setWidth).withSizeKeepingCentre (setWidth, height));
            row.removeFromLeft (6);
            checkBox.setBounds (row.withSizeKeepingCentre (row.getWidth(), height));
            area.removeFromTop (6);
        }
        else
        {
            area.removeFromTop (panelGap());
            auto row = area.removeFromTop (panelPickerHeight());
            if (presentationContext.referenceCompact)
            {
                const auto width = (row.getWidth() - 4) * 40 / 100;
                presetBox.setBounds (row.removeFromLeft (width)); row.removeFromLeft (4);
                checkBox.setBounds (row);
            }
            else
            {
                const auto width = (row.getWidth() - 8) * 30 / 100;
                presetBox.setBounds (row.removeFromLeft (width)); row.removeFromLeft (4);
                cueBox.setBounds (row.removeFromRight ((row.getWidth() - 4) * 35 / 100)); row.removeFromRight (4);
                checkBox.setBounds (row);
            }
        }
    }
    else if (current.separateComparisons && ! blindSession)
    {
        area.removeFromTop (panelGap());
        auto row = area.removeFromTop (detailedLayout() ? 40 : panelPickerHeight());
        auto b = row.removeFromLeft ((row.getWidth() - 5) / 2);
        row.removeFromLeft (5);
        if (detailedLayout())
        {
            versionBox.setBounds (b.removeFromBottom (25));
            checkBox.setBounds (row.removeFromBottom (25));
        }
        else
        {
            if (! (presentationContext.referenceCompact && current.comparisonSlot == 3))
            { b.removeFromLeft (14); row.removeFromLeft (14); }
            versionBox.setBounds (b); checkBox.setBounds (row);
            if (presentationContext.referenceCheck) checkBox.setBounds (b.getUnion (row));
        }
        songSetBox.setBounds (versionBox.getBounds()); // B の画面では同じ場所。100% は曲名だけを行いっぱいに
        songBox.setBounds (songSetBox.isVisible() ? checkBox.getBounds() : versionBox.getBounds().getUnion (checkBox.getBounds()));
        if (current.comparisonSlot == 3 && playbackButtons[1].isVisible() && ! presentationContext.referenceCompact)  // 300% 未満の B：曲の欄の右に FOLLOW A の切り替え
        {
            auto picker = songBox.getBounds();
            const auto font = minimumLabelFont (labelFont (presentationContext, typography::TextRole::action, typography::Composition::information), 14.0f);
            const auto width = juce::roundToInt (std::ceil (text_style::shownWidth (font, "FOLLOW A"))) + 14;
            songBox.setBounds (picker.withTrimmedRight (width + 4));
            playbackButtons[1].setBounds (picker.removeFromRight (width));
        }
        auto top = area.removeFromTop (selectionVisible (presetBox) || selectionVisible (cueBox)
            ? (detailedLayout() ? 38 : panelPickerHeight()) : 0);
        const auto width = selectionVisible (cueBox) ? (top.getWidth() - 5) * 3 / 5 : top.getWidth();
        presetBox.setBounds (top.removeFromLeft (width).removeFromBottom (detailedLayout() ? 22 : panelPickerHeight()));
        top.removeFromLeft (5);
        cueBox.setBounds (top.removeFromBottom (detailedLayout() ? 22 : panelPickerHeight()));
    }
    else if (detailedLayout() && ! blindSession)
    {
        area.removeFromTop (panelGap());
        auto selectors = area.removeFromTop (46);
        const int gap = 5;
        const int columnWidth = (selectors.getWidth() - gap * 3) / 4;
        presetBox.setBounds (selectors.removeFromLeft (columnWidth).removeFromBottom (27));
        selectors.removeFromLeft (gap);
        checkBox.setBounds (selectors.removeFromLeft (columnWidth).removeFromBottom (27));
        selectors.removeFromLeft (gap);
        candidateBox.setBounds (selectors.removeFromLeft (columnWidth).removeFromBottom (27));
        selectors.removeFromLeft (gap);
        cueBox.setBounds (selectors.removeFromBottom (27));
    }
    else if (! blindSession && (selectionVisible (presetBox) || selectionVisible (checkBox) || selectionVisible (candidateBox)))
    {
        if (selectionVisible (presetBox)) { auto row = area.removeFromTop (panelPickerHeight()); presetBox.setBounds (row); }
        area.removeFromTop (panelGap());
        auto selector = area.removeFromTop (panelPickerHeight());
        constexpr int gap = 5;
        if (selectionVisible (checkBox) && selectionVisible (candidateBox))
        {
            auto checkSelector = selector.removeFromLeft ((selector.getWidth() - gap) * 5 / 12);
            selector.removeFromLeft (gap);
            checkSelector.removeFromLeft (42);
            selector.removeFromLeft (14);
            checkBox.setBounds (checkSelector);
            candidateBox.setBounds (selector);
        }
        else if (selectionVisible (checkBox))
        {
            selector.removeFromLeft (42);
            checkBox.setBounds (selector);
        }
        else
        {
            selector.removeFromLeft (68);
            candidateBox.setBounds (selector);
        }
    }
    if (presentationContext.referenceCompact && current.comparisonSlot == 3 && playbackButtons[1].isVisible())
    {
        const auto font = minimumLabelFont (labelFont (presentationContext, typography::TextRole::action, typography::Composition::information), 14.0f);
        const auto width = juce::roundToInt (std::ceil (text_style::shownWidth (font, "LOOP")))
            + juce::roundToInt (std::ceil (text_style::shownWidth (font, "FOLLOW A"))) + 35;
        auto row = area.withTrimmedTop (panelGap()).removeFromTop (panelPickerHeight()).removeFromRight (width);
        layoutPlayback (row);
    }
    if (presentationContext.referenceCheck && ! checkPage() && ! blindSession
        && (! detailedLayout() || presentationContext.density == observatory::Density::observatory)
        && (! presentationContext.referenceCompact || detailsOpen))
    {
        auto row = area.removeFromTop (panelPickerHeight());
        if (! presentationContext.referenceCompact && matchButton.isVisible())
        { matchButton.setBounds (row.removeFromRight (50)); row.removeFromRight (3); }
        if (singleChartCheck() && detailsButton.isVisible())
        { detailsButton.setBounds (row.removeFromRight (68)); row.removeFromRight (3); }
        if (songSwitch.isVisible())
        {
            const auto width = SongSwitch::widthFor ("CUE", presentationContext);
            songSwitch.setBounds (row.removeFromRight (width)); row.removeFromRight (3);
        }
        if (presentationContext.referenceCompact && cueBox.isVisible())
        { cueBox.setBounds (row.removeFromRight (70)); row.removeFromRight (3); }
        else if (presentationContext.density == observatory::Density::observatory && cueBox.isVisible())
        { cueBox.setBounds (row.removeFromLeft (juce::jmin (154, row.getWidth() / 3))); row.removeFromLeft (6); }
        layoutPlayback (row);
    }
    if (! blindSession && showCheckPurpose (area)) area.removeFromTop (checkPurposeRowHeight());
    area.removeFromTop (chartFirst ? chart_first::chartTopGapFor (width) : observationTopGap (area));
    const bool rowInPanel = keepPanelStatus (area);
    auto footer = rowInPanel ? area.removeFromBottom (statusRowHeight()) : juce::Rectangle<int> {};
    if (checkPage()) area.removeFromBottom (checkFooterHeightFor (area));
    else if (presentationContext.referenceCheck && presentationContext.density == observatory::Density::observatory
             && ! current.viewBindings.empty()
             && current.viewBindings[referencePrimaryViewIndex (current, presentationContext)] == "spectrum_low" && ! listeningCheck()
             && area.getHeight() >= 18 + 96 + 2 * main_frame::insetFor (presentationContext))
        area.removeFromBottom (18);
    // The page's main window, in the frame the page draws around it (paint). B の一覧と BALANCE は枠の外の広さのまま。
    observationArea = area.reduced (main_frame::insetFor (presentationContext), main_frame::insetFor (presentationContext));
    auto comparisonBounds = observationArea;
    if (changeNotesView.isVisible())
    {
        const bool expanded = changeNotesView.isExpanded();
        changeNotesView.setBounds(expanded ? observationArea : comparisonBounds.removeFromBottom(44));
        comparisonView.setVisible(!expanded);
    }
    comparisonView.setBounds (comparisonBounds);
    auto chartRow = area;
    if (chartFirst) chartRow.removeFromBottom (chart_first::chartBottomGapFor (width));
    songList.setBounds (chartRow.withWidth (juce::roundToInt (static_cast<float> (chartRow.getWidth()) * (chartFirst ? 0.42f : 0.52f))));
    balanceBounds = chartFirst
        ? (songList.isVisible() ? chartRow.withTrimmedLeft (songList.getWidth() + chart_first::chartGap) : chartRow)
        : area.withTrimmedTop (panelGap()).withTrimmedLeft (songList.getWidth() + 6);
    const auto switchWidth = OverlaySwitch::widthFor (current.overlay.all, presentationContext);  // 描き方は ALL の時だけ
    if (! chartFirst) overlaySwitch.clearChartRows();
    if (presentationContext.referenceCompact && current.comparisonSlot == 3)
    {
        overlaySwitch.setBounds (targetBar.getBounds().removeFromTop (24).removeFromLeft (OverlaySwitch::width));
        if (overlaySwitch.isVisible()) overlaySwitch.toFront (false);
    }
    else if (chartFirst)
    {
        if (targetBar.isVisible()) chartControlRow.removeFromRight (chart_first::detailsWidth (width) + chart_first::rowGap);
        auto drawing = juce::Rectangle<int> {};
        if (current.overlay.all)
            drawing = balanceBounds.reduced (9, 0).withTrimmedTop (27).removeFromTop (OverlaySwitch::height + 2)
                .removeFromRight (switchWidth - OverlaySwitch::width - OverlaySwitch::gap);
        overlaySwitch.setChartRows (chartControlRow.removeFromRight (OverlaySwitch::width), drawing);
    }
    else
        overlaySwitch.setBounds (juce::Rectangle<int> (switchWidth, OverlaySwitch::height)
                                     .withPosition (balanceBounds.getRight() - 9 - switchWidth, balanceBounds.getY() + (chartFirst ? 27 : 3)));
    layoutAWindowControls();
    // 状態の行（ボタンは StatusStrip の子）。足元の段に出すときはエディターが置く（REF の中では隠す）。
    if (statusStrip.getParentComponent() == this)
    {
        statusStrip.setInFooter (false);
        statusStrip.setVisible (rowInPanel && ! statusRowConcealed());
        if (rowInPanel) statusStrip.setBounds (footer);
    }
    statusStrip.resized();
    layoutSelectionReadouts();
    if (changeNotesView.isVisible() && changeNotesView.isExpanded())
    {
        // Reading is a local pane below the role buttons, not an overlay on controls.
        auto notesArea = panelArea().withTrimmedTop(panelHeaderHeight());
        notesArea = notesArea.reduced(main_frame::insetFor(presentationContext));
        for (auto* child : getChildren())
            if (child != &changeNotesView && child->isVisible() && child->getBounds().intersects(notesArea))
                child->setVisible(false);
        changeNotesView.setBounds(notesArea);
        changeNotesView.toFront(false);
    }
}

void Component::configureAWindowControls()
{
    for (size_t index = 0; index < aWindowControls.size(); ++index)
    {
        auto& control = aWindowControls[index];
        control.setComponentID ("reference-a-window-" + juce::String (static_cast<int> (index)));
        control.onChoose = [this] (AWindowControl::Target opened, AWindowControl::Choice choice, int seconds) { if (onSelectAWindow) onSelectAWindow (opened, choice, seconds); };
        control.onReset = [this] (AWindowControl::Target opened) { if (onResetAWindow) onResetAWindow (opened); };
        addChildComponent (control);
    }
}

// A の窓を選ぶボタンは、A の窓の線を描く図の凡例の上にだけ出す：B の Balance（300%）と、C の Cue の図（200% と 300%）。
void Component::layoutAWindowControls()
{
    std::array<juce::Rectangle<int>, 3> areas {};
    if (chartFirstB() && ! comparisonView.isVisible())
        areas[0] = referenceBalanceAWindowArea (balanceBounds.toFloat(), current, presentationContext, true);
    else if (detailedLayout() && ! guideShown && ! isBlindSession (current.blindPhase) && ! comparisonView.isVisible())
    {
        if (songList.isVisible()) areas[0] = referenceBalanceAWindowArea (balanceBounds.toFloat(), current, presentationContext);
        else if (! (current.separateComparisons && current.comparisonSlot == 3) && ! (current.separateComparisons && current.comparisonSlot == 2 && listeningCheck())
                 && (presentationContext.density != observatory::Density::observatory || ! presentationContext.referenceCheck
                     || ! observationWindowBounds().isEmpty()))
            areas = referenceAWindowAreas (observationArea.toFloat(), current, presentationContext);
    }
    for (size_t index = 0; index < aWindowControls.size(); ++index)
    {
        auto& control = aWindowControls[index];
        control.setChoice (current.aWindows.of (current.comparisonSlot), current.aWindows.secondsOf (current.comparisonSlot));
        control.setFromStart (! chartFirstB() && ! songList.isVisible() && current.song.shown);  // C の SONG の図は A FROM START
        control.setTarget (current.aWindowTarget);
        control.setBounds (areas[index]);
        control.setVisible (! areas[index].isEmpty());
    }
}

juce::Rectangle<int> Component::observationWindowBounds() const noexcept
{
    // REF の枠は、実際に見える主役の窓を一つだけ囲む：V の比較の窓か、C の設定された図の群。B の一覧と BALANCE、
    // 耳で聴き比べる Check の案内は囲まない（paint と同じ条件）。
    if (guideShown || isBlindSession (current.blindPhase)) return {};
    if (changeNotesView.isVisible() && changeNotesView.isExpanded()) return changeNotesView.getBounds();
    if (comparisonView.isVisible()) return observationArea;
    if (chartFirstB()) return balanceBounds;
    if ((detailedLayout() || standardCheckChart()) && ! songList.isVisible() && ! (current.separateComparisons && current.comparisonSlot == 3)
        && ! (current.separateComparisons && current.comparisonSlot == 2 && listeningCheck())
        && (! standardCheckChart() || ! presentationContext.referenceCheck || observationArea.getHeight() >= 96)
        && configuredReferenceViewsFit (observationArea.toFloat(), current))
        return observationArea;
    return {};
}

}
