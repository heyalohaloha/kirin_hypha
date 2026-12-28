#include "BinaryData.h"
#include "HyphaKeptArt.h"
#include "HyphaPairLabels.h"
#include "PluginEditor.h"
#include "HyphaFaultTriggers.h"
#include "HyphaRecordBindingNotice.h"
#include "HyphaKeyLight.h"
#include "HyphaTextStyle.h"
#include "measure/ScreenReaderActive.h"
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
    std::shared_ptr<const hypha::metric_face::MetricChassisPair> meterArtwork()
    {
        using namespace BinaryData;
        return hypha::kept_art::Store::get<hypha::metric_face::MetricChassisPair> (
            hypha::kept_art::Item::metricChassis, [] { return hypha::metric_face::MetricChassisPair {
                { juce::ImageFileFormat::loadFrom (hybrid_vu_chassis_single_png, static_cast<size_t> (hybrid_vu_chassis_single_pngSize)),
                  { 1531.0f, 1251.0f } }, // Centre on the full 3072 x 2048 single-dial original.
                juce::ImageFileFormat::loadFrom (hybrid_vu_chassis_png, static_cast<size_t> (hybrid_vu_chassis_pngSize)) }; });
    }
}

KirinHyphaEditor::KirinHyphaEditor (KirinHyphaProcessorBase& p)
    : juce::AudioProcessorEditor (&p), processorRef (p), isPost (p.isPostRole()),
      observatoryView (isPost ? hypha::observatory::Role::post
                              : hypha::observatory::Role::pre, {}, meterArtwork)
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
    observatorySizeIndex = juce::jmin ((size_t) processorRef.spectrumSizePreference(),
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
    observatoryView.onActionNotice = [this] (const juce::String& text) { showActionNotice (text); }; observatoryView.onActionRefusal = [this] (const juce::String& text) { showActionRefusal (text); };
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
                               ? hypha::analysis_navigation::publicPage (AnalysisPage::attack) : AnalysisPage::meters);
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
    feedbackStrip.onAction = [this] { handleFooterAction(); };
    feedbackStrip.onRecovery = [this] (hypha::fault::Id id) { faultAction (id, true); };
    scaleRoot.addChildComponent (feedbackStrip);
    signalMuteNotice.attach (*this, processorRef, isPost, observatoryView);
    signalMuteNotice.onRefused = [this] (const juce::String& reason) { showActionRefusal (reason); };
    scaleRoot.addChildComponent (helpLineBar);

   #if ! KIRIN_HYPHA_PRE_DISPLAY
    spectrumToggle.setVisible (false);
   #endif
    setObservatoryDomain (observatoryDomain);
    resized();
    refreshObservatory();
    // Producer JSON and meter snapshots advance at 100 ms. Spectrum raises this same timer to
    // 30 Hz only while its exact-pair exchange is active; every normal meter stays at 10 Hz.
    setEditorPresentationRate (ui::preDisplayPresentationHz);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (isPost && observatoryDomain == hypha::observatory::Domain::time)
        setAnalysisPage (processorRef.timePagePreference());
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
    // Concentric with the header's lamp socket (7.5 px in); the name keeps its place.
    led.setBounds (connection.removeFromLeft (10).withWidth (7).withSizeKeepingCentre (7, 7));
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
    double now, bool recordBanner, const juce::String& persistentError)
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
        && ! recordBanner && ! pendingAutomaticNotices.isEmpty() && automaticNoticeMayShow())
    {
        namedMatchToastScope = {}; toastText = pendingAutomaticNotices[0];
        feedbackStrip.faults.report (hypha::fault::trigger (toastText), now);
        pendingAutomaticNotices.remove (0);
        toastUntil = now + 3.0;
        automaticPairNotice = false;
        comparisonNoticeReason = KIRIN_COMPARISON_REASON_NONE;
    }

    sayNoticeAfterRefusal (now);
    // Direct user-action feedback must remain visible even while a persistent producer error is
    // present (R-28). After the three-second toast, the persistent error automatically returns;
    // the short acknowledgement is the lowest-priority informational state.
    if (now < toastUntil && toastText.isNotEmpty()) text = scopedMatchToastText();
    if (text.isEmpty() && persistentError.isNotEmpty())
        text = persistentError;
    else if (text.isEmpty() && recordBanner)
        text = "Now recording"; // not "Recording": a Reference check has that name (v33z285)

    if (now >= toastUntil)
        { namedMatchToastScope = {}; toastText.clear(); }
    const bool repairOffered = offerMissingPairRepair (text, recordBanner);
    const bool userLine = now < toastUntil && toastText.isNotEmpty();
    const auto direct = userLine ? hypha::fault::fromNotice (toastText) : hypha::fault::Id::none;
    const bool suppress = repairOffered || informationBlockedByBlind()
        || (userLine && direct == hypha::fault::Id::none);
    const auto reported = feedbackStrip.faults.current (now, ! suppress && isVisible() && (getPeer() == nullptr || isShowing()));
    if (reported == hypha::fault::Id::none && (direct != hypha::fault::Id::none
            || hypha::fault::fromNotice (text) != hypha::fault::Id::none)) text.clear();
    const auto faultId = feedbackStrip.present (reported, faultAction (reported, false), text);
    const auto spoken = reported == hypha::fault::Id::none ? text : hypha::fault::copy (reported).full();
    const auto previousNotice = shownNotice;
    shownNotice = text;
    feedbackRead = true;

    if (repairOffered) feedbackStrip.setRepairActionVisible();
    else feedbackStrip.setUnpairActionVisible (automaticPairNotice && now < toastUntil && text == toastText);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    const auto slot = referenceView.state().comparisonSlot;
    const bool compactReference = isPost && referenceView.isVisible()
        && logicalPresentationContext().logicalWidth == 300 && referenceView.state().separateComparisons
        && (slot == 1 || slot == 2 || slot == 3);
    observatoryView.setCompactReferenceNotices (compactReference);
   #endif
    const bool card = faultId != hypha::fault::Id::none; // the card above the footer says it; the footer keeps its own state
    observatoryView.setFeedback (card && ! observatoryView.statusStripFolded() ? juce::String() : text);
    // The strip also carries the footer's short status (WAITING, BYPASSED) while nothing else shows,
    // and then the chain timing the user turned on (POST only; empty otherwise).
    const auto footerStatus = observatoryView.footerStatus();
    auto displayText = card ? text : observatoryView.feedback();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (! compactReference)
   #endif
        if (displayText.isEmpty()) displayText = footerStatus.isNotEmpty() ? footerStatus : chainFooterText;
    // 小さい LEVEL には中央に案内を置く場所が無い。まだ測っていない間は、この帯で次の 1 手を言う。
    if (displayText == "WAITING" && observatoryView.domain() == hypha::observatory::Domain::level)
        displayText = "Play to see loudness, even without PRE.";
    feedbackStrip.setFeedback (displayText);
    layoutBodyAndFeedback();
    // Speak only a new, actually displayed ordinary notice. Neither hidden Blind notices nor
    // the continuously changing fallback status should become a spoken disclosure.
    if (text != previousNotice && text.isNotEmpty() && (card || observatoryView.feedback() == text)
        && isShowing() && ! informationBlockedByBlind())
    {
        const auto* messages = juce::MessageManager::getInstanceWithoutCreating();
        if (messages && messages->isThisTheMessageThread()
            && hypha::measure_face::current_item::screenReaderActive())
            juce::AccessibilityHandler::postAnnouncement (hypha::i18n::tr (spoken),
                juce::AccessibilityHandler::AnnouncementPriority::low);
    }
}
void KirinHyphaEditor::layoutBodyAndFeedback()
{
    // One parent-owned geometry boundary, also called when feedback changes the shell without
    // changing editor size; never call parent resized() here (it would persist size and re-enter).
    observatoryView.setCardReserve (feedbackStrip.faultShown() == hypha::fault::Id::none ? 0 : feedbackStrip.boundsFor (observatoryView.cardRoom()).getHeight() + 2);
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
    bool shown = (feedbackStrip.faultShown() != hypha::fault::Id::none || observatoryView.statusStripFolded() || feedbackStrip.repairActionVisible() || (automaticPairNotice && nowSecs() < toastUntil)) && feedbackStrip.text().isNotEmpty();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    shown = shown && ! localBlindOpen && ! liveBlindOpen;
   #endif
    auto stripBounds = observatoryView.statusStripBounds();
    const bool card = feedbackStrip.faultShown() != hypha::fault::Id::none; // inset like the footer, just above it
    if (card)
        stripBounds = observatoryView.statusStripFolded() && ! observatoryView.hybridVuVisible() ? stripBounds.reduced (4, 0)
                    : observatoryView.cardRoom();
    feedbackStrip.setBounds (feedbackStrip.boundsFor ((automaticPairNotice && nowSecs() < toastUntil) ? stripBounds.withTop (juce::jmin (stripBounds.getY(), stripBounds.getBottom() - 20)) : stripBounds));
    feedbackStrip.setVisible (shown);
    observatoryView.setFoldedLevelNoticeHeight (shown && observatoryView.statusStripFolded() && (card || observatoryView.feedback().isNotEmpty())
        ? juce::jmax (0, observatoryView.bodyBounds().getBottom() - feedbackStrip.getY()) : 0); // follow the painted notice; keep LEVEL facts above it
    if (shown) // raise the strip only when a visible body has overtaken it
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
    orderFrontOverlays();
}
