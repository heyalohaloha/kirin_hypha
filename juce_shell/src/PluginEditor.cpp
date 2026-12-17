#include "BinaryData.h"
#include "HyphaPairLabels.h"
#include "PluginEditor.h"
#include "HyphaRecordBindingNotice.h"
#include "HyphaKeyLight.h"
#include "HyphaTextStyle.h"
#if ! KIRIN_HYPHA_PRE_DISPLAY
 #include "HyphaAttackUiContract.h"
#endif

using hypha::COL_FLORA;
using hypha::COL_MUTED;
using hypha::COL_NORMAL;
using hypha::COL_SPECTRUM_DELTA;

namespace
{
    namespace ui = hypha::ui_contract;
    const auto& meterArtwork()
    {
        using namespace BinaryData;
        static const auto artwork = std::make_shared<const hypha::metric_face::MetricChassisPair> (
            hypha::metric_face::MetricChassisPair {
                { juce::ImageFileFormat::loadFrom (hybrid_vu_chassis_single_png, static_cast<size_t> (hybrid_vu_chassis_single_pngSize)),
                  { 1531.0f, 1251.0f } }, // Centre on the full 3072 x 2048 single-dial original.
                juce::ImageFileFormat::loadFrom (hybrid_vu_chassis_png, static_cast<size_t> (hybrid_vu_chassis_pngSize)) });
        return artwork;
    }
}

KirinHyphaEditor::KirinHyphaEditor (KirinHyphaProcessorBase& p)
    : juce::AudioProcessorEditor (&p), processorRef (p), isPost (p.isPostRole()),
      observatoryView (isPost ? hypha::observatory::Role::post
                              : hypha::observatory::Role::pre, meterArtwork())
{
    addMouseListener (&unavailableClicks, true);
    analysisOwnerToken = processorRef.beginAnalysisUiSession();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    seenLegacyTimeRestore = processorRef.legacyTimeRestoreSerial();
    const bool openAttackAtLaunch = hypha::analysis_navigation::drumEntryInRelease && isPost
        && juce::SystemStats::getEnvironmentVariable (
            hypha::attack_ui::activationEnvironmentVariable, {})
               .trim() == hypha::attack_ui::activationValue;
   #endif
    tooltip.setLookAndFeel (&tooltipLookAndFeel);
    setLookAndFeel (&textLookAndFeel);
    syncLanguage (false); // before the first layout, which then uses the language shown
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (false);
    setFocusContainerType (juce::Component::FocusContainerType::keyboardFocusContainer);
    // One opaque Observatory root lets Windows present a completed frame instead of compositing
    // intermediate transformed children.
    scaleRoot.setOpaque (true);
    // The editor's logical coordinates: the key light stands above them (HyphaKeyLight.h).
    scaleRoot.getProperties().set (hypha::key_light::rootProperty, true);
    addAndMakeVisible (scaleRoot);
    observatorySizeIndex = juce::jmin (
        (size_t) processorRef.spectrumSizePreference(),
        hypha::observatory::sizePresets.size() - 1u);
    observatoryDomain = hypha::observatory::domainFromState (
        isPost ? hypha::observatory::Role::post : hypha::observatory::Role::pre,
        processorRef.observatoryDomainPreference());
    observatoryView.setTarget (hypha::observatory::targetFromState (
        isPost ? hypha::observatory::Role::post : hypha::observatory::Role::pre,
        processorRef.observatoryTargetPreference()));
    observatoryView.setTimeRange (hypha::observatory::timeRangeFromState (
        processorRef.observatoryTimeRangePreference()));
    configureMeterContext(); setResizable (true, false);
    setConstrainer (&sizeConstrainer);
    addAndMakeVisible (resizeGrip);
    addMouseListener (this, true); // the help line follows the pointer over every child
    updateResizeLimits();
    const auto storedSizeStamp = processorRef.observatoryEditorSizePreference();
    const auto storedEditorSize = hypha::observatory::unpackEditorSize (storedSizeStamp);
    auto initialWidth = storedEditorSize.width;
    auto initialHeight = storedEditorSize.height;
    if (! hypha::observatory::validEditorSize (initialWidth, initialHeight))
    {
        const auto fallback = hypha::observatory::sizePresets[observatorySizeIndex];
        initialWidth = fallback.width;
        initialHeight = fallback.height;
    }
    const auto allowedInitial = sizeConstrainer.allowedSize ({ initialWidth, initialHeight });
    initialWidth = allowedInitial.width;
    initialHeight = allowedInitial.height;
    // Clamping the presentation on open must not replace the host's saved size.
    applyObservedEditorSize (storedSizeStamp, { initialWidth, initialHeight });
    editorSizePersistenceReady = true;
    observatoryView.onBodyLayoutChanged = [this] { layoutBodyAndFeedback(); };
    observatoryView.setHybridVuOnRecordEnabled (processorRef.hybridVuOnRecordPreference());
    observatoryView.setManualHybridVuVisible (processorRef.manualHybridVuSelection());
    configureNavigationActions();
    observatoryView.onTimeRangeChange = [this] (auto range) { chooseWatchTimeRange (range); };
    observatoryView.onSizeChange = [this] (hypha::observatory::SizePreset preset)
    {
        // A size this display cannot hold wraps to 100%.
        if (preset.width > sizeConstrainer.getMaximumWidth())
            preset = hypha::observatory::sizePresets.front();
        for (size_t index = 0; index < hypha::observatory::sizePresets.size(); ++index)
            if (hypha::observatory::sizePresets[index].width == preset.width)
            {
                observatorySizeIndex = index;
                processorRef.setSpectrumSizePreference ((uint8_t) index);
            }
        setSize (preset.width, preset.height);
    };
    observatoryView.onCapture = [this] { beginObservatoryCapture(); };
    observatoryView.onInformation = [this] { showInformationMenu(); };
    observatoryView.onActionNotice = [this] (const juce::String& text) { showActionNotice (text); };
    observatoryView.onAutomaticNotice = [this] (const juce::String& text, bool showing) { showAutomaticNotice (text, showing); };
    configureUpdateChecking();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    observatoryView.onRecordBodyOwnershipChange = [this] (bool)
    {
        updateAnalysisBodyPresentation();
    };
   #endif
    scaleRoot.addAndMakeVisible (observatoryView);
    configureMeasureSavedNotice();
    scaleRoot.addAndMakeVisible (led);
    observatoryView.onLoudnessChange = [this] (bool shortTerm)
    {
        processorRef.setUseShortTermLoudness (shortTerm);
        observatoryView.setShortTermLoudness (shortTerm);
    };

    scaleRoot.addAndMakeVisible (nameField);

    if (isPost)
    {
        nameField.setTitle ("PRE pair selection");
        nameField.setDescription ("Press Return to choose a PRE");
        nameField.setPrefix (hypha::pair_labels::prefix);
        nameField.setFallback (hypha::pair_labels::unpaired);
        nameField.setLockedTooltip (hypha::pair_labels::locked);
        nameField.setEnabledTooltip (hypha::pair_labels::choose);
        nameField.setModelName (processorRef.pairDisplayName());
        nameField.onSelect = [this] { selectPairPreview(); };
        // Locked during playback: the PRE menu opens and says how to change the connection.
        nameField.onLocked = [this] { showCandidateMenu(); };
        nameField.onPreviewDemand = [this] { refreshPairPreview (true); };
        nameField.setWantsKeyboardFocus (true);

        // The arrow beside PAIR owns exact connection selection only.
        pairDropdown.setTitle ("Pair menu");
        pairDropdown.setDescription (hypha::pair_labels::choose);
        pairDropdown.setTooltip ("PRE connection");
        pairDropdown.setColour (juce::TextButton::buttonColourId, hypha::kFieldFill);
        pairDropdown.setColour (juce::TextButton::textColourOnId,  COL_FLORA);
        pairDropdown.setColour (juce::TextButton::textColourOffId, COL_FLORA);
        pairDropdown.onClick = [this] { showCandidateMenu(); };
        scaleRoot.addAndMakeVisible (pairDropdown);

       #if ! KIRIN_HYPHA_PRE_DISPLAY
        observatorySizeIndex = juce::jmin (
            (size_t) processorRef.spectrumSizePreference(),
            ui::spectrumSizePresets.size() - 1u);
        spectrumToggle.setButtonText ("ANALYSIS");
        spectrumToggle.setTooltip (ui::spectrumTooltip (false));
        spectrumToggle.setColour (juce::TextButton::buttonColourId, hypha::kFieldFill);
        spectrumToggle.setColour (juce::TextButton::textColourOnId, COL_SPECTRUM_DELTA);
        spectrumToggle.setColour (juce::TextButton::textColourOffId, COL_MUTED);
        spectrumToggle.onClick = [this]
        {
            setAnalysisPage (analysisPage == AnalysisPage::meters
                               ? hypha::analysis_navigation::publicPage (AnalysisPage::attack)
                               : AnalysisPage::meters);
        };
        scaleRoot.addAndMakeVisible (spectrumToggle);
        timePageNavigation.onPageChange = [this] (AnalysisPage page) { requestTimePage (page); };
        spectrumSizeToggle.setTitle ("Spectrum size");
        spectrumSizeToggle.setDescription (
            "Cycle POST Analysis between 100, 125, 150, and 200 percent");
        spectrumSizeToggle.setColour (juce::TextButton::buttonColourId, hypha::kFieldFill);
        spectrumSizeToggle.setColour (juce::TextButton::textColourOnId, COL_SPECTRUM_DELTA);
        spectrumSizeToggle.setColour (juce::TextButton::textColourOffId, COL_SPECTRUM_DELTA);
        spectrumSizeToggle.onClick = [this] { cycleSpectrumSize(); };
        configureSpectrumCallbacks();
        perceptualView.onChannelModeChange = [this] (uint8_t channelMode)
        {
            const auto accepted = processorRef.setSpectrumChannelMode (channelMode);
            return accepted ? (syncAnalysisDemand(), true) : false;
        };
        updateSpectrumSizeControl();
        scaleRoot.addChildComponent (timePageNavigation);
        scaleRoot.addChildComponent (spectrumSizeToggle);
        scaleRoot.addChildComponent (spectrumView);
        scaleRoot.addChildComponent (perceptualView);
        scaleRoot.addChildComponent (absoluteView);
        scaleRoot.addChildComponent (attackView);
        configureReferenceAudition();
        configureLocalBlindProduct();
        configureLiveCompare();
        configureLiveBlind();
       #endif
    }
    else
    {
        nameField.onCommit = [this] (const juce::String& n) { processorRef.setPreName (n); };
        nameField.setPrefix ("SOURCE ");
        nameField.setEnabledTooltip ("Click to edit this PRE name.");
        nameField.setModelName (processorRef.preName());
        nameField.setFallback (instanceId8());
    }

    feedbackStrip.onClick = [this]
    {
        if (automaticPairNotice && nowSecs() < toastUntil && feedbackStrip.text() == toastText) showCandidateMenu();
        else if (chainFooterText.isNotEmpty() && feedbackStrip.text() == chainFooterText)
            showInformationMenu(); // the chain timing's details and its switch
        else
            showFeedbackInformationMenu();
    };
    feedbackStrip.onAction = [this] { unpairAutomaticNotice(); };
    scaleRoot.addChildComponent (feedbackStrip);
    scaleRoot.addChildComponent (helpLineBar);

   #if ! KIRIN_HYPHA_PRE_DISPLAY
    spectrumToggle.setVisible (false);
   #endif
    setObservatoryDomain (observatoryDomain);
    resized();
    refreshObservatory();
    // Producer JSON and meter snapshots advance at 100 ms. Spectrum raises this same timer to
    // 30 Hz only while its exact-pair exchange is active; every normal meter stays at 10 Hz.
    startTimerHz (ui::preDisplayPresentationHz);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (openAttackAtLaunch && ! processorRef.surroundMeasurementOnly())
    {
        observatorySizeIndex = ui::spectrumSizePresets.size() - 1u;
        observatoryDomain = hypha::observatory::Domain::time;
        observatoryView.setDomain (observatoryDomain);
        setAnalysisPage (AnalysisPage::attack);
    }
   #endif
}
juce::String KirinHyphaEditor::instanceId8() const
{
    return processorRef.instanceId().substring (0, 8);
}
void KirinHyphaEditor::paint (juce::Graphics& g)
{
    bg.draw (g, getLocalBounds()); // mycelium PNG over BG (R-12: pure chrome)
    g.setColour (COL_NORMAL);
    g.setFont (hypha::labelFont (hypha::presentation::forEditor (getWidth(), getHeight()),
                                 hypha::typography::TextRole::shellTitle));
    hypha::text_style::drawText (g, isPost ? ui::postTitle : ui::preTitle,
                titleArea,
                juce::Justification::centredLeft);
    // Spectrum page changes only this separator to its cool accent; meter pages keep flora.
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    g.setColour (analysisPage != AnalysisPage::meters
                   ? COL_SPECTRUM_DELTA : COL_FLORA);
   #else
    g.setColour (COL_FLORA);
   #endif
    g.fillRect ((float) ui::margin, (float) floraY,
                (float) (getWidth() - 2 * ui::margin), 1.0f);
}
void KirinHyphaEditor::resized()
{
    size_t nearestPreset = 0u;
    for (size_t index = 0u; index < hypha::observatory::sizePresets.size(); ++index)
        if (getWidth() >= hypha::observatory::sizePresets[index].width)
            nearestPreset = index;
    observatorySizeIndex = nearestPreset;
    if (editorSizePersistenceReady && ! blindHoldsEditorSize()
        && (getWidth() != editorSizeWritten.width || getHeight() != editorSizeWritten.height))
    {
        editorSizeWritten = { getWidth(), getHeight() };
        processorRef.setSpectrumSizePreference ((uint8_t) nearestPreset);
        if (hypha::observatory::validEditorSize (getWidth(), getHeight()))
            editorSizeStoredStamp = hypha::observatory::packEditorSize (editorSizeWritten);
        if (processorRef.setObservatoryEditorSizePreference (getWidth(), getHeight()))
        {
            editorSizeStateDirty = true;
            editorSizeLastChangedAt = nowSecs();
        }
    }
   #if defined (KIRIN_HYPHA_U07Q)
    auto content = getLocalBounds();
    auto diagnostic = content.removeFromBottom (hypha::u07q::EditorControls::height);
    qualificationControls.setBounds (diagnostic.withTrimmedRight (hypha::EditorResizeGrip::geometryFor (getWidth(), getHeight()).side));
    const auto viewport = hypha::observatory::displayViewport (content.getWidth(), content.getHeight());
   #else
    const auto viewport = hypha::observatory::displayViewport (getWidth(), getHeight());
   #endif
    scaleRoot.setTransform (juce::AffineTransform());
    scaleRoot.setBounds (0, 0, viewport.width, viewport.height);
    scaleRoot.setBufferedToImage (false);
    scaleRoot.setTransform (juce::AffineTransform::scale (viewport.scale));
    observatoryView.setDisplayedEditorSize (getWidth(), getHeight());
    observatoryView.setBounds (scaleRoot.getLocalBounds());
    observatoryView.toBack();
    applyPresentationContext();
    auto connection = observatoryView.connectionBounds().reduced (4, 2);
    led.setBounds (connection.removeFromLeft (10).withSizeKeepingCentre (7, 7));
    if (isPost)
    {
        nameField.setPrefix (getWidth() < 450 ? "" : "PAIR ");
        pairDropdown.setBounds (connection.removeFromRight (ui::pairDropdownWidth));
        connection.removeFromRight (ui::pairDropdownGap);
    }
    const bool showName = true; nameField.setVisible (showName);
    observatoryView.setExternalConnectionLabelVisible (showName);
    if (showName)
        nameField.setBounds (connection);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (isPost)
    {
        spectrumToggle.setVisible (false);
        spectrumSizeToggle.setVisible (false);
        updateTimePageNavigation();
        layoutReferenceAudition();
        timePageNavigation.toFront (false);
    }
   #endif
    layoutBodyAndFeedback();
    feedbackStrip.toFront (false);
    if (observatoryView.hybridVuVisible()) observatoryView.toFront (false);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (isPost) layoutLocalBlindProduct();
   #endif
    resizeGrip.setVisible (isResizable());
    resizeGrip.place (getLocalBounds());
}
#if ! KIRIN_HYPHA_PRE_DISPLAY
void KirinHyphaEditor::cycleSpectrumSize()
{
    if (analysisPage == AnalysisPage::meters)
        return;
    observatorySizeIndex = (observatorySizeIndex + 1u) % ui::spectrumSizePresets.size();
    processorRef.setSpectrumSizePreference ((uint8_t) observatorySizeIndex);
    updateSpectrumSizeControl();
    const auto preset = ui::spectrumSizePresets[observatorySizeIndex];
    setSize (preset.width, preset.height);
}

void KirinHyphaEditor::updateSpectrumSizeControl()
{
    const auto preset = ui::spectrumSizePresets[observatorySizeIndex];
    spectrumSizeToggle.setButtonText (preset.buttonText);
    spectrumSizeToggle.setTooltip (preset.tooltip);
}
#endif

hypha::presentation::Context KirinHyphaEditor::logicalPresentationContext() const
{
    const auto viewport = hypha::observatory::displayViewport (getWidth(), getHeight());
    return hypha::presentation::forEditor (viewport.width, viewport.height);
}
void KirinHyphaEditor::updateResizeLimits()
{
    // The display containing the editor sets the steps and the
    // largest size; host window chrome (title bar, borders) stays outside its usable area.
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* display = displays.getDisplayForRect (getScreenBounds());
    if (display == nullptr) display = displays.getPrimaryDisplay();
    const auto scale = display != nullptr ? (float) display->scale : 1.0f;
    const auto largest = display != nullptr
        ? hypha::observatory::largestEditorSizeWithin (display->userArea.getWidth() - 32,
                                                       display->userArea.getHeight() - 64, scale)
        : hypha::observatory::EditorSize { 900, 600 };
    sizeConstrainer.setDisplayScale (scale);
    sizeConstrainer.setSizeLimits (300, 200, largest.width, largest.height);
}

void KirinHyphaEditor::updateFeedback (
    double now, bool keeping, const juce::String& persistentError)
{
    juce::String text;

    // LISTEN owns its stopped/missing-data guidance, including while timing is unverified.
    if (comparisonNoticeReason == KIRIN_COMPARISON_REASON_PRE_INACTIVE
        && processorRef.liveCompareStatus().active)
    {
        toastText.clear();
        comparisonNoticeReason = KIRIN_COMPARISON_REASON_NONE;
    }

    const bool wavWaiting = persistentError == hypha::record_ui::wavWaiting;
    if (feedbackRead && (shownNotice.isEmpty() || (wavWaiting && shownNotice == persistentError))
        && now >= toastUntil && (persistentError.isEmpty() || wavWaiting)
        && ! keeping && ! pendingAutomaticNotices.isEmpty() && automaticNoticeMayShow())
    {
        toastText = pendingAutomaticNotices[0];
        pendingAutomaticNotices.remove (0);
        toastUntil = now + 3.0;
        automaticPairNotice = false;
        comparisonNoticeReason = KIRIN_COMPARISON_REASON_NONE;
    }

    // Direct user-action feedback must remain visible even while a persistent producer error is
    // present (R-28). After the three-second toast, the persistent error automatically returns;
    // the short acknowledgement is the lowest-priority informational state.
    if (now < toastUntil && toastText.isNotEmpty())
        text = toastText;
    else if (persistentError.isNotEmpty())
        text = persistentError;
    else if (keeping)
        text = "Keeping";

    if (now >= toastUntil)
        toastText.clear();
    shownNotice = text;
    feedbackRead = true;

    feedbackStrip.setUnpairActionVisible (automaticPairNotice && now < toastUntil && text == toastText);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    const auto slot = referenceView.state().comparisonSlot;
    const bool compactReference = isPost && referenceView.isVisible()
        && logicalPresentationContext().logicalWidth == 300 && referenceView.state().separateComparisons
        && (slot == 1 || slot == 2 || slot == 3);
    observatoryView.setCompactReferenceNotices (compactReference);
   #endif
    observatoryView.setFeedback (text);
    // The strip also carries the footer's short status (WAITING, BYPASSED) while nothing else shows,
    // and then the chain timing the user turned on (POST only; empty otherwise).
    const auto footerStatus = observatoryView.footerStatus();
    auto displayText = observatoryView.feedback();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (! compactReference)
   #endif
        if (displayText.isEmpty()) displayText = footerStatus.isNotEmpty() ? footerStatus : chainFooterText;
    feedbackStrip.setFeedback (displayText);
    layoutBodyAndFeedback();
}
void KirinHyphaEditor::layoutBodyAndFeedback()
{
    // One parent-owned geometry boundary, also called when feedback changes the shell without
    // changing editor size. Component::setBounds is a no-op for equal rectangles; never call
    // parent resized() from the shell callback (it would persist size and re-enter the shell).
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (isPost)
    {
        const auto body = observatoryView.analysisBodyBounds();
        timePageNavigation.setBounds (observatoryView.timeNavigationBounds());
        for (auto* pane : std::array<juce::Component*, 4> { &spectrumView, &perceptualView, &absoluteView, &attackView })
            if (pane->getBounds() != body) pane->setBounds (body);
        layoutReferenceBody (body);
    }
   #endif
    bool shown = (observatoryView.statusStripFolded() || (automaticPairNotice && nowSecs() < toastUntil)) && feedbackStrip.text().isNotEmpty();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    shown = shown && ! localBlindOpen && ! liveBlindOpen;
   #endif
    const auto stripBounds = observatoryView.statusStripBounds();
    feedbackStrip.setBounds ((automaticPairNotice && nowSecs() < toastUntil) ? stripBounds.withTop (juce::jmin (stripBounds.getY(), stripBounds.getBottom() - 20)) : feedbackStrip.boundsFor (stripBounds));
    feedbackStrip.setVisible (shown);
    // Raise the strip only when a visible body has overtaken it.
    if (shown)
    {
        const int index = scaleRoot.getIndexOfChildComponent (&feedbackStrip);
        for (int i = index + 1; i < scaleRoot.getNumChildComponents(); ++i)
            if (auto* child = scaleRoot.getChildComponent (i); child->isVisible()
                && child->getBounds().intersects (feedbackStrip.getBounds()))
            { feedbackStrip.toFront (false); break; }
    }
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    placeReferenceStatus();
   #endif
    layoutMeasureSavedNotice();
}

#if ! KIRIN_HYPHA_PRE_DISPLAY
// 2026-10-04（状態の表示はどの画面でも左下に）：足元の段があるとき（150% 以上）は、REF の状態の行もほかの
// 画面と同じ足元の左（LIVE／HOLD の場所）に出し、REF の中の 1 段を図に回す。知らせ（通知・Keeping など）が出ている
// あいだは知らせを出し、状態の行は隠すだけで図の高さは変えない。ただし承認・VERSION BLIND のボタンがあるときは、
// どちらも隠さないよう行を REF の一番下へ戻す。足元の段が無い 100%・125% は REF の一番下。
// 計測の更新ごとに呼ばれるので、置き場所・大きさ・見え方が変わったときだけ前に出す（描き直しは REF の setState）。
void KirinHyphaEditor::placeReferenceStatus()
{
    if (! isPost) return;
    auto& strip = referenceView.footerStatusStrip();
    const auto footer = observatoryView.statusStripBounds();
    const bool feedbackShown = observatoryView.feedback().isNotEmpty();
    const bool footerMode = ! observatoryView.statusStripFolded() && ! footer.isEmpty() && ! referenceView.wantsReferenceStatusInPanel()
                         && ! (referenceView.state().separateComparisons && (referenceView.state().comparisonSlot == 1
                                                                        || referenceView.state().comparisonSlot == 2))
                         && ! (feedbackShown && referenceView.statusRowHasControls());
    referenceView.setStatusInFooter (footerMode);
    if (footerMode)
    {
        const bool moved = strip.getParentComponent() != &scaleRoot;
        if (moved) scaleRoot.addChildComponent (strip);
        strip.setInFooter (true);
        const bool shown = referenceView.isVisible() && ! feedbackShown && ! referenceView.statusRowConcealed();
        const bool changed = moved || strip.getBounds() != footer || strip.isVisible() != shown;
        strip.setBounds (footer);
        strip.setVisible (shown);
        if (shown && changed) strip.toFront (false);
    }
    else if (strip.getParentComponent() != &referenceView)
    {
        referenceView.addChildComponent (strip);
        referenceView.resized();
    }
}
#endif
