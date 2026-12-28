#include "HyphaDisplayNumber.h"
#include "HyphaReferenceComponent.h"
#include "HyphaReferenceCheckNow.h"
#include "HyphaReferenceChartFirstGeometry.h"
#include "HyphaReferenceCompactBalance.h"
#include "HyphaReferenceWindowMaterial.h"

#include "HyphaMainFrame.h"
#include "HyphaReferenceSelectorLookAndFeel.h"
#include "HyphaReferenceMetricPainter.h"
#include "HyphaReferenceVisuals.h"
#include "HyphaReferenceBalance.h"
#include "HyphaReferenceStatusModel.h"
#include "HyphaReferenceGuide.h"
#include "HyphaReferenceDisplayText.h"
#include "HyphaTheme.h"
#include "HyphaTextStyle.h"
#include "HyphaReferenceHelpText.h"
#include "HyphaReferenceVersionRows.h"

#include <algorithm>
#include <utility>

namespace hypha::reference_ui
{
namespace
{
void configureSelector (juce::ComboBox& box, const juce::String& componentId,
                        const juce::String& title, const juce::String& tooltip)
{
    box.setComponentID (componentId);
    box.setTitle (title);
    box.setDescription (tooltip);
    box.setTooltip (tooltip);
    box.setWantsKeyboardFocus (true);
    box.setColour (juce::ComboBox::backgroundColourId, kFieldFill.withAlpha (0.94f));
    box.setColour (juce::ComboBox::outlineColourId, COL_MUTED.withAlpha (0.46f));
    box.setColour (juce::ComboBox::textColourId, COL_NORMAL);
    box.setColour (juce::ComboBox::arrowColourId, COL_FLORA.withAlpha (0.84f));
}

}

Component::Component()
{
    setOpaque (false);
    addMouseListener (this, true);  // 子の上でも、指している項目の説明を下の行に出す（HyphaReferenceHoverHelp.cpp）
    addChildComponent (comparisonView);
    changeNotesView.setComponentID("reference-change-notes");
    addChildComponent(changeNotesView);
    changeNotesView.onExpansionChanged = [this](bool) { setState(State(current)); };
    connectionStatus.setComponentID ("reference-connection");
    connectionStatus.setText ("OS", juce::dontSendNotification);
    connectionStatus.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (connectionStatus);
    // Labels and buttons show their text in the current language (INV-S40).
    setLookAndFeel (&selectorLookAndFeel);
    presetBox.setLookAndFeel (&selectorLookAndFeel);
    versionBox.setLookAndFeel (&selectorLookAndFeel);
    checkBox.setLookAndFeel (&selectorLookAndFeel);
    candidateBox.setLookAndFeel (&selectorLookAndFeel);
    cueBox.setLookAndFeel (&selectorLookAndFeel);
    configureSelector (presetBox, "reference-preset", "CHECK SET", help_text::checkPurpose);
    configureSelector (versionBox, "reference-version", "V Version",
                       help_text::versionMixContext);
    versionBox.setTextWhenNothingSelected ("Choose Version");
    versionBox.setElsewhereTitle (versionsElsewhereTitle);
    configureSelector (checkBox, "reference-check", "Check",
                       "Temporarily call a Check received from Kirin OS.");
    configureSelector (candidateBox, "reference-candidate", "B Source",
                       "Replace B with a prepared past Version or Reference for this audition.");
    configureSelector (cueBox, "reference-cue", "Cue",
                       "Choose a prepared listening position for this audition.");
    aButton.setComponentID ("reference-a");
    bButton.setComponentID ("reference-b");
    cButton.setComponentID ("reference-c");
    blindButton.setComponentID ("reference-blind");
    actionButton.setComponentID ("reference-action");
    aButton.setTitle ("Audition A");
    bButton.setTitle ("Audition V");
    cButton.setTitle ("Audition C Check");
    blindButton.setTitle ("Start Version Blind");
    aButton.setTooltip ("Return to the live DAW mix (A).");
    bButton.setTooltip (help_text::versionMixContext);
    blindButton.setTooltip (
        "Start a separate Version Blind trial. CHECK SET settings and facts are hidden.");
    actionButton.setTooltip ("Press to take the next step.");
    presetBox.onChange = [this]
    {
        checkChangeNotice.clear();
        const auto id = selectedOptionId (presetBox, current.presets);
        if (id.isNotEmpty() && onSelectPreset) onSelectPreset (id);
    };
    checkBox.onChange = [this]
    {
        checkChangeNotice.clear();
        const auto id = selectedOptionId (checkBox, current.checks);
        if (id.isNotEmpty() && onSelectCheck) onSelectCheck (id);
    };
    candidateBox.onStaleChoice = [this]
    {
        if (onExplain) onExplain ("The Reference list changed. Open it again.");
    };
    candidateBox.onChange = [this]
    {
        const auto id = selectedOptionId (candidateBox, current.candidates);
        if (id.isNotEmpty() && onSelectCandidate)
        {
            const auto index = candidateBox.getSelectedId() - 1;
            if (index >= 0 && index < static_cast<int> (current.candidates.size()))
                onSelectCandidate (id, current.candidates[static_cast<size_t> (index)].revisionId);
        }
    };
    cueBox.onChange = [this]
    {
        const auto id = selectedOptionId (cueBox, current.cues);
        if (id.isNotEmpty() && onSelectCue) onSelectCue (id);
    };
    aButton.onClick = [this] { requestRole (0); };
    bButton.onClick = [this] { requestRole (1); };
    blindButton.onClick = [this] { requestVersionBlind(); };
    actionButton.onClick = [this] { if (onAction) onAction(); };
    cButton.onClick = [this] { requestRole (2); };
    versionBox.onChange = [this]
    { if (onSelectVersion) onSelectVersion (selectedOptionId (versionBox, current.versions)); };
    for (size_t i = 0; i < selectionReadouts.size(); ++i)
    {
        auto& label = selectionReadouts[i];
        label.setComponentID ("reference-selection-value-" + juce::String (static_cast<int> (i)));
        label.setColour (juce::Label::textColourId, COL_TEXT_SECONDARY);
        label.setMinimumHorizontalScale (1.0f);
        addChildComponent (label);
    }
    addAndMakeVisible (versionBox);
    addAndMakeVisible (cButton);
    addAndMakeVisible (presetBox);
    addAndMakeVisible (checkBox);
    addAndMakeVisible (candidateBox);
    addAndMakeVisible (cueBox);
    addAndMakeVisible (aButton);
    addAndMakeVisible (bButton);
    statusStrip.addChildComponent (blindButton);
    statusStrip.addChildComponent (actionButton);
    statusStrip.paintRow = [this] (juce::Graphics& g, juce::Rectangle<int> row, bool) { paintStatusRow (g, row); };
    statusStrip.layoutRow = [this] (juce::Rectangle<int> row)
    {
        layoutStatusRow (row);
        const auto full = statusLineWhole();
        const auto spoken = !statusRowConcealed() && statusLineShown() && statusStrip.isVisible()
            ? i18n::tr (full.isNotEmpty() ? full : statusTextLayout (row).line.text) : juce::String();
        if (statusStrip.getDescription() != spoken) statusStrip.setDescription (spoken);
    };
    statusStrip.wholeText = [this] { return statusLineWhole(); };
    statusStrip.footerFill = BG;
    addChildComponent (statusStrip);
    configureRoles();
    configureCheckPage();
    configureAWindowControls();
    targetBar.onRequest = [this] (const auto& request) { if (onTargetRequest) onTargetRequest (request); };
    addChildComponent (targetBar);
    targetBar.onLayoutChange = [this] { setState (State (current)); };
}

void Component::mouseMove (const juce::MouseEvent& event)
{
    const auto local = event.getEventRelativeTo (this).position;
    const auto next = observationArea.toFloat().contains (local) ? local : juce::Point<float> { -1.0f, -1.0f };
    if (next != current.chartPointer)
    {
        current.chartPointer = next;
        repaint (observationArea);
    }
}

void Component::mouseExit (const juce::MouseEvent&)
{
    current.chartPointer = { -1.0f, -1.0f };
    repaint (observationArea);
}

juce::StringArray Component::checkNowCandidates() const
{
    return presentationContext.referenceCompact ? juce::StringArray {} : checkNowLines (current);
}

void Component::setState (State next)
{
    next.chartPointer = current.chartPointer;
    next.overlayPointed = current.overlayPointed;
    next.checkChartIndex = next.viewBindings == current.viewBindings && next.checkId == current.checkId
        ? current.checkChartIndex : 0;
    if (compactChartMenuActive && (next.comparisonSlot != current.comparisonSlot
        || next.presetId != current.presetId || next.checkId != current.checkId
        || next.candidateId != current.candidateId || next.cueId != current.cueId
        || next.aWindowTarget.epoch != current.aWindowTarget.epoch
        || next.viewBindings != current.viewBindings || next.followA != current.followA
        || isBlindSession (next.blindPhase)))
    {
        ++chartMenuEpoch;
        compactChartMenuActive = false;
        chartOffsetValue = nullptr;
    }
    current = std::move (next);
    current.checkDetailsOpen = detailsOpen;
    presentationContext.referenceCheck = current.separateComparisons && current.comparisonSlot == 2;
    presentationContext.referenceCompact = presentationContext.logicalWidth == 300 && current.separateComparisons
        && current.comparisonSlot >= 1 && current.comparisonSlot <= 3;
    selectorLookAndFeel.setPresentationContext (presentationContext);
    passPresentationContext (*this, presentationContext);
    passPresentationContext (statusStrip, presentationContext);
    prepareDisplayNames (current);
    setTitle (current.title);
    connectionStatus.setFont (labelFont (presentationContext, typography::TextRole::unit, typography::Composition::information));
    connectionStatus.setTooltip (current.osOnline ? "Kirin OS connected"
        : current.libraryReceived ? "Kirin OS offline / received sets available" : "Waiting for Kirin OS");
    connectionStatus.setTitle (connectionStatus.getTooltip());
    connectionStatus.setColour (juce::Label::textColourId, current.osOnline ? COL_LED_BLUE : COL_MUTED);
    const bool blindSession = isBlindSession (current.blindPhase);
    connectionStatus.setVisible (! blindSession && ! presentationContext.referenceCompact);
    const auto showsLiveA = versionSourceShowsLiveA (current);
    aButton.setToggleState (showsLiveA || (! current.bSelected && current.switchingSlot == 0), juce::dontSendNotification);
    bButton.setToggleState (! showsLiveA && current.bSelected && (! current.separateComparisons
        || current.audibleComparisonSlot == 1), juce::dontSendNotification);
    cButton.setToggleState (current.bSelected && current.audibleComparisonSlot == 2, juce::dontSendNotification);
    syncSourceButtons();
    aButton.setVisible (! blindSession);
    bButton.setVisible (! blindSession);
    cButton.setVisible (! blindSession && current.separateComparisons);
    versionBox.setVisible (! blindSession && current.separateComparisons);
    const bool versionChosen = current.separateComparisons && current.versionId.isNotEmpty()
        && current.libraryReceived && current.osAccess != os_access::State::unowned;
    blindButton.setVisible (! blindSession
        && (!current.separateComparisons || current.comparisonSlot == 1)
        && (versionChosen || canStartBlind (current))
        && (! current.separateComparisons || current.blindLargeScreen || versionDetailsOpen)
        && (! presentationContext.referenceCompact || versionDetailsOpen));
    unavailable::set (blindButton, (! current.separateComparisons && ! current.blindLargeScreen) || canStartBlind (current)
                       || canArmVersionBlind (current),
                      current.blindLowerAApprovalRequired ? juce::String ("Press LOWER A & START to begin")
                                                          : unavailableText (current, true));
    blindButton.setButtonText (current.separateComparisons || current.blindLargeScreen ? "VERSION BLIND" : "BLIND 300%");
    blindButton.setTitle (current.separateComparisons || current.blindLargeScreen ? "Start Version Blind" : "Open Blind at 300%");
    syncSelectionControl (presetBox, current.presets, current.presetId);
    syncSelectionControl (versionBox, current.versions, current.versionId);
    syncSelectionControl (checkBox, current.checks, current.checkId);
    syncSelectionControl (candidateBox, current.candidates, current.candidateId);
    syncSelectionControl (cueBox, current.cues, current.cueId);
    if (current.candidatePreparationPending) unavailable::set (cueBox, false, "Preparing the song; try again in a moment");
    const bool showDetailedSelectors = detailedLayout() && ! blindSession;
    presetBox.setVisible (!blindSession && !current.presets.empty());
    checkBox.setVisible (! blindSession && ! current.checks.empty());
    candidateBox.setVisible (! blindSession && ! current.separateComparisons && ! current.candidates.empty());
    cueBox.setVisible ((showDetailedSelectors || (current.separateComparisons && !blindSession))
        && !current.cues.empty());
    syncRoles (blindSession);
    syncCheckPage (blindSession);
    const bool chartFirst = chartFirstB();
    const bool smallChart = chartFirst && chart_first::compactChart (presentationContext.logicalWidth);
    songSetBox.getProperties().set (ReferenceSelectorLookAndFeel::captionProperty, chartFirst && ! smallChart ? "SET" : "");
    songBox.getProperties().set (ReferenceSelectorLookAndFeel::captionProperty, chartFirst && ! smallChart ? "SONG" : "");
    songSetBox.getProperties().set (ReferenceSelectorLookAndFeel::chartValueProperty, chartFirst);
    songBox.getProperties().set (ReferenceSelectorLookAndFeel::chartValueProperty, chartFirst);
    const auto help = [smallChart] (const juce::ComboBox& box, const char* caption, const char* description)
    {
        if (! smallChart) return juce::String (description);
        const auto heading = i18n::current() == i18n::Language::japanese
            ? juce::String::fromUTF8 (juce::String (caption) == "SET" ? u8"セット" : u8"曲") : juce::String (caption);
        return heading + (box.getText().isNotEmpty() ? ": " + box.getText() + "\n" : "\n") + i18n::tr (description);
    };
    const auto elsewhere = current.songInOtherSet.isNotEmpty() && ! (current.targetsEnabled && current.targets.collection.selected.isNotEmpty()) ? i18n::tr ("Other set: %1").replace ("%1", current.songInOtherSet) + "\n" : juce::String {};
    songSetBox.setTooltip (help (songSetBox, "SET", "Choose a Reference set Kirin OS ranked for Hypha."));
    songBox.setTooltip (elsewhere + help (songBox, "SONG", "Choose the Reference song B plays. A stays the current DAW input."));
    syncPlayback (blindSession);
    targetBar.setVisible (current.targetsEnabled && current.separateComparisons && current.comparisonSlot == 3 && ! blindSession);
    targetBar.update (current.targets, presentationContext, current.aKirin && current.aKirin->frames >= 30, shortPanel(), chartFirst);
    if (guideShown && targetBar.isVisible() && ! current.libraryReceived)
    {
        for (auto* box : { &presetBox, &versionBox, &checkBox, &candidateBox, &cueBox, &checkSongBox }) box->setVisible (false);
        matchButton.setVisible (false);
    }
    actionButton.setButtonText (current.comparisonSlot == 2 && current.action.kind == ActionKind::lowerAAndPlay
        ? "LOWER A " + hypha::display_number::fixedAscii (-current.action.offer.db, 1) + " dB TO LISTEN" : current.actionText);
    actionButton.setAttention (false);
    actionButton.setTooltip ("Press to take the next step.");
    actionButton.setVisible (! blindSession && current.actionText.isNotEmpty());
    const bool notesHidden = guideShown || !versionPage() || blindSession;
    changeNotesView.setNotes(current.changeNotes, notesHidden, presentationContext, current.versionId);
    changeNotesView.setVisible(!notesHidden && current.changeNotes != nullptr);
    comparisonView.setVisible (! guideShown && current.separateComparisons && current.comparisonSlot == 1 && ! blindSession
        && !(changeNotesView.isVisible() && changeNotesView.isExpanded()));
    const auto emptyB = current.versionId.isEmpty() ? juce::String ("Choose Version")
        : current.versionStep == SourceStep::ready ? juce::String ("Preparing V overview")
        : stepText (current.versionStep);
    comparisonView.update (current.visualTimeline, current.visualPositionSeconds, presentationContext,
                           blindSession, current.visualPreferences, emptyB);
    resized();
    const auto shownGuide = !blindSession && guideShown ? guide (current) : Guide {};
    const auto spokenGuide = !blindSession && guideShown
        ? i18n::tr (shownGuide.heading) + "\n" + i18n::tr (shownGuide.detail) : juce::String();
    if (getDescription() != spokenGuide) setDescription (spokenGuide);
    repaint();
    statusStrip.repaint();  // 足元の段にあるときは REF の子ではないので、別に描き直す
}

bool Component::detailedLayout() const noexcept
{
    return observatory::isFullDensity (presentationContext.density);
}



}
