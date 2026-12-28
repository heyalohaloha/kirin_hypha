#include "HyphaDisplayNumber.h"
#include "HyphaObservatoryView.h"
#include "HyphaTimeSnapshotPainter.h"
#include "measure/MeasureCompactInventory.h"
#include "HyphaComparisonPresentation.h"
#include "HyphaRunSummary.h"
#include "HyphaSurfaceMaterial.h"
#include "HyphaTimeHistoryPainter.h"
#include "HyphaTextStyle.h"
#include "HyphaFooterNoticeFont.h"
#include "HyphaFooterActionFont.h"
#include "HyphaQueuedStartText.h"

#include <cmath>
#include <utility>

namespace hypha::observatory
{
namespace
{
void drawPanel (juce::Graphics& g, juce::Rectangle<int> area,
                ExperienceFamily family, float corner)
{
    const auto opacity = family == ExperienceFamily::compactMeter ? 0.96f : 0.76f;
    surface_material::paintPanel (g, area.toFloat(), opacity, corner);
}
}

void View::setNoteAvailability (bool osOwned, bool recording)
{
    // The former Keep/Record NOTE entry is retired. Preserve existing files and
    // internal close handling; do not offer or announce an obsolete action.
    juce::ignoreUnused (osOwned, recording);
    noteButton.setVisible (false);
    noteButton.setTitle ({});
    noteButton.setDescription ({});
    noteButton.setTooltip ({});
}

void View::setRecordActive (bool active)
{
    if (recordActive == active) return;
    recordActive = active;
    resized();
}

void View::setChainReadout (juce::String text, bool caution)
{
    if (chainReadoutText == text && chainReadoutCaution == caution) return;
    const bool appears = chainReadoutText.isEmpty() != text.isEmpty();
    chainReadoutText = std::move (text);
    chainReadoutCaution = caution;
    if (appears) resized(); // a status beside it gives up the room the timing needs, or takes it back
    repaint (sessionArea);
}

void View::layoutFooterActions (juce::Rectangle<int> actions)
{
    const bool reference = selectedDomain == Domain::reference;
    const bool full = captureEntryAvailable (role, currentPreset()) && ! reference
                   && ! measurementOnlySurround;
    hybridVuButton.setVisible (! captureFrame && ! measurementOnlySurround);
    clearPeakClipButton.setVisible (false);
    operationsButton.setVisible (! captureFrame);
    stopButton.setVisible (role == Role::post && recordActive && ! captureFrame
                           && ! measurementOnlySurround);
    resetButton.setVisible (false); // Reset Meter Session has one entry in MENU.
    noteButton.setVisible (false); // former Record NOTE is not an ordinary control
    captureButton.setVisible (false); // Image Capture has one entry in MENU.
    localBlindButton.setVisible (full && localBlindEntryEnabled && ! captureFrame);
    unavailable::set (localBlindButton, ! recordActive, "Finish Record before PRE / POST Blind");
    localBlindButton.setButtonText (reference ? "LIVE BLIND" : "BLIND");
    const auto blindHelp = recordActive ? i18n::tr ("Finish Record before PRE / POST Blind")
        : i18n::tr (localBlindButton.getDescription()) + "\n" + i18n::tr (live_compare_ui::realtimeBounceNotice);
    localBlindButton.setTooltip (blindHelp);
    // A POST that offers comparison keeps LISTEN and A/B; greyed, a click says why (INV-LC9).
    const bool entryShown = liveCompareState.entryEnabled || liveCompareState.entrySupported;
    candidateCompareButton.setVisible (full && entryShown && ! captureFrame);
    liveCompareButton.setVisible (full && entryShown && ! captureFrame);
    for (auto* entry : { &candidateCompareButton, &liveCompareButton })
        unavailable::set (*entry, liveCompareState.entryEnabled, liveCompareState.entryRefusal);
    for (auto* entry : { &candidateCompareButton, &liveCompareButton }) // greyed: the reason also under the pointer
        entry->setTooltip (! entry->isEnabled() && *liveCompareState.entryRefusal != 0 ? i18n::tr (liveCompareState.entryRefusal)
            : entry->getDescription() + "\n" + live_compare_ui::realtimeBounceNotice);
    liveCompareButton.setButtonText ("LISTEN");
    if (layoutLiveCompareFooter (actions))
        return;
    // Keep the former internal stop route reserved; no obsolete NOTE slot.
    juce::Array<juce::Button*> visible;
    if (full && ! captureFrame)
    {
        visible = { &hybridVuButton, &stopButton };
        if (liveCompareButton.isVisible()) visible.add (&liveCompareButton);
        if (localBlindButton.isVisible()) visible.add (&localBlindButton);
        if (candidateCompareButton.isVisible()) visible.add (&candidateCompareButton);
        visible.add (&operationsButton);
    }
    else
        for (auto* button : { &hybridVuButton, &stopButton, &operationsButton })
            if (button->isVisible()) visible.add (button);
    juce::Array<int> widths;
    int wanted = 0;
    for (auto* button : visible)
    {
        const auto width = footerButtonWidth (button->getButtonText());
        widths.add (width);
        wanted += width;
    }
    if (wanted > actions.getWidth() && visible.size() > 1 && visible.getLast() == &operationsButton)
    {
        // Use free space first: the status rail on this row or, with the status on the row above,
        // the empty left of this row up to the guide button.
        const bool statusBeside = sessionArea.getY() == actions.getY();
        const bool statusAbove = sessionArea.getBottom() <= actions.getY();
        const auto leftLimit = statusBeside ? sessionArea.getX()
            : ! statusAbove ? actions.getX()
            : guideButton.isVisible() && ! guideArea.isEmpty() ? guideArea.getRight() + 4
            : footerArea.getX() + 4;
        const auto borrow = juce::jlimit (0, wanted - actions.getWidth(),
            juce::jmax (0, actions.getX() - leftLimit));
        actions.setLeft (actions.getX() - borrow);
        if (statusBeside)
            sessionArea.setRight (juce::jmin (sessionArea.getRight(), actions.getX()));
        int remaining = juce::jmax (0, actions.getWidth() - widths.getLast());
        int nominal = wanted - widths.getLast();
        for (int i = 0; i + 1 < widths.size(); ++i)
        {
            const auto original = widths[i];
            const auto fitted = measure_face::fitFooterSlot (original, remaining, nominal);
            widths.set (i, fitted);
            remaining -= fitted;
            nominal -= original;
        }
    }
    placeFooterButtons (visible, widths, actions);
}

int View::footerButtonWidth (const juce::String& text) const
{
    const auto actionFont = footer_action_font::forText (presentationContext(), text);
    return juce::roundToInt (std::ceil (text_style::shownWidth (actionFont, text) + 12.0f));
}

// Each button gets its minimum width, and the rest of the rail is shared out evenly.
void View::placeFooterButtons (const juce::Array<juce::Button*>& visible,
                               const juce::Array<int>& minimumWidths, juce::Rectangle<int> actions)
{
    int minimumTotal = 0;
    for (const auto width : minimumWidths)
        minimumTotal += width;
    auto flexible = juce::jmax (0, actions.getWidth() - minimumTotal);
    for (int index = 0; index < visible.size(); ++index)
    {
        const auto remaining = visible.size() - index;
        const auto width = minimumWidths[index] + flexible / remaining;
        flexible -= flexible / remaining;
        visible[index]->setBounds ((index + 1 == visible.size()
            ? actions : actions.removeFromLeft (width)).reduced (1, 2));
    }
}

int View::statusStripHeight (bool withNotice) const
{
    const auto context = presentationContext();
    const int minimum = juce::roundToInt (monoFont (context, typography::TextRole::status).getHeight()) + 5;
    // The same 5 px as the empty strip: a one-line notice comes and goes without moving the graph.
    return ! withNotice || feedbackText.isEmpty() || compactReferenceNotices ? minimum : juce::jmax (minimum,
        footer_notice_font::wrappedHeight (context, feedbackText, bodyArea.getWidth() - 12) + 5);
}

juce::String View::footerStatusText() const
{
    if (measurementFormatHeld) return formatHeldByRecord ? "FORMAT HELD / STOP RECORD" : "CHANGING FORMAT";
    if (recordDisplayAvailable)
    {
        if (recordDisplay.phase == KIRIN_RECORD_DISPLAY_FINALIZING) return "RECORD FINALIZING";
        if (recordDisplay.phase == KIRIN_RECORD_DISPLAY_UNAVAILABLE || recordDisplay.phase == KIRIN_RECORD_DISPLAY_RESULT_HOLD)
        {
            if (recordDisplay.close_artifact == 4) return "Record file could not be written";
            if (recordDisplay.close_artifact == 3) return "Record closed with diagnostic data only";
            if (recordDisplay.close_artifact == 2) return "Pair not confirmed when Record closed";
        }
        if (recordDisplay.phase == KIRIN_RECORD_DISPLAY_UNAVAILABLE) return "Final measurement unavailable";
        if (recordDisplay.phase == KIRIN_RECORD_DISPLAY_RESULT_HOLD) return "RECORD RESULT";
    }
    // 始める前の確認は AUTO の見出しが言うので、足元で同じ「確認中」を重ねない。
    if (autoPresented() && measurement.active())
        return measurePanelVisible() && measurement.automatic.stage == measure_face::SessionStage::preparing
            ? juce::String() : measure_face::plot::stageLabel (measurement.automatic.stage);
    // The footer describes the accepted visible result, not the idle DAW meter.
    // Never claim a saved result without the existing current-token receipt.
    // Once the DAW plays again the rail goes back to the meter's own state.
    const bool playing = frameAvailable && observatoryFrame.meter.state == KIRIN_METER_SESSION_ACTIVE;
    // 途中で止まった AUTO の結果が出ている間は、足元を「待機中」にしない（画面の途中結果と食い違う）。
    // SIGNAL も同じ：止まった測定の結果が出ている間は「途中結果」。
    if (! playing && ((measurePanelVisible() && autoPresented() && measurement.automatic.measured > 0
            && measurement.automatic.stage == measure_face::SessionStage::stopped)
        || (measureResponsePresented() && signalResultPartial()
            && (measurement.signal.takeInterrupted || acceptsMeasureFilePresentation (measureFileToken)))))
        return i18n::current() == i18n::Language::japanese
            ? juce::String::fromUTF8 (u8"途中結果") : juce::String ("Partial result");
    if (! playing && measurePanelVisible() && ! measureDisclosureBlocked && acceptsMeasureFilePresentation (measureFileToken))
    {
        const auto complete = i18n::current() == i18n::Language::japanese
            ? juce::String::fromUTF8 (u8"測定完了") : juce::String ("Measurement complete");
        const auto saved = i18n::current() == i18n::Language::japanese
            ? juce::String::fromUTF8 (u8"結果を保存済み") : juce::String ("Result saved");
        if (autoPresented() && measurement.automatic.stage == measure_face::SessionStage::complete)
        {
            const bool partial = measurement.automatic.status.startsWith ("PARTIAL ");
            const bool savedCurrent = savedAutoFilePresentation == measureFileToken;
            if (partial)
                return i18n::current() == i18n::Language::japanese
                    ? juce::String::fromUTF8 (savedCurrent ? u8"一部結果を保存済み" : u8"一部測定が完了")
                    : juce::String (savedCurrent ? "Partial result saved" : "Partial measurement complete");
            return savedCurrent ? saved : complete;
        }
        if (measureLiveSelected() && showingFinishedSound && lastSoundToken == measureFileToken)
            return lastSoundSaved ? saved : complete;
        if (measureResponsePresented() && ! measurement.signal.takeRequested && ! measurement.signal.takeInterrupted)
            return complete; // SIGNAL has no persisted saved-state receipt in this view.
    }
    // SOUND の図が鳴っている音を描いている間は、LEVEL 側の計測がまだ空でも「待機中」と言わない。
    if (measureLiveSelected() && ! showingFinishedSound && measureSoundSnapshot.count > 0 && heldSoundResult() == 0
        && observatoryFrame.signal_state != KIRIN_SIGNAL_STATE_BYPASSED)
        return "LIVE";
    if (! frameAvailable || observatoryFrame.meter.state == KIRIN_METER_SESSION_EMPTY)
        return "WAITING";
    if (observatoryFrame.signal_state == KIRIN_SIGNAL_STATE_BYPASSED)
        return "BYPASSED";
    // LIVE only while the meter advances: ACTIVE input whose meter stopped is held (INV-S15).
    if (! currentFactsAvailable() || observatoryFrame.meter_stalled != 0u) return "HOLD";
    if (measurementOnlySurround) return "5.1 MEASURE";
    // A Record that went on past its first pass: the TRACE ends there, later passes reach the
    // summary and the meters (INV-R10).
    if (recordDisplayAvailable && recordDisplay.phase == KIRIN_RECORD_DISPLAY_LIVE
        && observatoryFrame.record_first_pass_only != 0u)
        return "LIVE / TRACE: FIRST PASS ONLY";
    return "LIVE";
}

void View::paintFooter (juce::Graphics& g, const ShellLayout&)
{
    drawPanel (g, footerArea, experienceFamily(), 4.0f);
    auto session = sessionArea.reduced (6, 0);
    const auto& meter = observatoryFrame.meter;
    const auto state = footerStatusText();
    const auto seconds = frameAvailable && meter.sample_rate > 0
        ? static_cast<double> (meter.active_frames) / static_cast<double> (meter.sample_rate) : 0.0;
    const bool referenceWaiting = domain() == Domain::reference && state == "WAITING";
    g.setColour (referenceWaiting ? COL_MUTED.interpolatedWith (COL_NORMAL, .55f)
                                  : frameAvailable ? COL_TEXT_SECONDARY : COL_TEXT_TERTIARY);
    chainReadoutShown = false;
    if (! captureFrame)
    {
        // The state and the chain readout use the footer buttons' size, so the rail reads as one row.
        g.setFont (monoFont (presentationContext(), typography::TextRole::action));
        // Version/build identity belongs to the information menu. It must not compete with
        // live state in this narrow rail (the old development label rendered as "d...").
        const auto font = g.getCurrentFont();
        auto label = state;
        if (autoPresented() && state == "HOLD") label = i18n::current() == i18n::Language::japanese
            ? juce::String::fromUTF8 (u8"更新待ち") : juce::String ("Awaiting update");
        if (text_style::shownWidth (font, label) > (float) session.getWidth())
            label = state == "BYPASSED" ? "BYP" : state == "WAITING" ? "WAIT"
                  : state == "5.1 MEASURE" ? "5.1" : measurementFormatHeld ? "FORMAT"
                  : state.startsWith ("LIVE / TRACE") ? "TRACE: 1ST PASS" : state;
        // The chain timing the user asked to keep in view goes right of the state. Where the two do
        // not fit, it takes the place of LIVE, HOLD or WAITING, shortened if it must be, while the
        // states that call for action keep the rail. Feedback owns the rail while it lasts, and
        // the folded sizes show the readout in the editor's strip instead.
        const auto width = (float) session.getWidth();
        const auto labelWidth = text_style::shownWidth (font, label);
        auto chain = chainReadoutText; // then without spaces, then "LOAD 31%/70%"
        for (const auto& shorter : { chainReadoutText.replace (" / ", "/"),
                                     chainReadoutText.replace (" / ", "/").fromFirstOccurrenceOf ("CHAIN ", false, false) })
            if (text_style::shownWidth (font, chain) > width) chain = shorter;
        // A status in the strip over the body leaves the rail to the state and the chain timing.
        const bool railFree = feedbackText.isEmpty() || statusStripOverBody;
        const bool chainWanted = railFree && chainReadoutText.isNotEmpty();
        const bool both = chainWanted && labelWidth + 12.0f + text_style::shownWidth (font, chainReadoutText) <= width;
        const bool replaces = chainWanted && ! both && ! measurementFormatHeld
            && (state == "LIVE" || state == "HOLD" || state == "WAITING")
            && ! chainReadoutText.endsWith ("--") && text_style::shownWidth (font, chain) <= width;
        // A state longer than the rail (as "Measurement complete" at 600 wide) takes two lines, where no word
        // has to break for it.
        bool twoLines = text_style::shownWidth (font, label) > width
            && text_style::shownWrappedHeight (label, font, session.getWidth()) <= (float) session.getHeight();
        if (twoLines && i18n::current() != i18n::Language::japanese)
            for (const auto& word : juce::StringArray::fromTokens (label, " ", {}))
                twoLines = twoLines && text_style::shownWidth (font, word) <= width;
        if (railFree && ! replaces && twoLines)
            text_style::drawLines (g, label, session, juce::Justification::centredLeft, 2);
        else if (railFree && ! replaces)
            text_style::drawEllipsized (g, label, session, juce::Justification::centredLeft);
        if (both || replaces)
        {
            g.setColour (chainReadoutCaution ? COL_FLORA_BR : COL_TEXT_SECONDARY);
            text_style::drawText (g, both ? chainReadoutText : chain, session,
                                  both ? juce::Justification::centredRight : juce::Justification::centredLeft, false);
            chainReadoutShown = true;
        }
        // Beside a status in the rail: resized() kept the room right of the status button.
        if (! railFree && chainReadoutText.isNotEmpty() && statusButton.isVisible())
        {
            const auto room = session.withLeft (statusButton.getRight() + 6);
            auto beside = chainReadoutText;
            for (const auto& shorter : { chainReadoutText.replace (" / ", "/"),
                                         chainReadoutText.replace (" / ", "/").fromFirstOccurrenceOf ("CHAIN ", false, false) })
                if (text_style::shownWidth (font, beside) > (float) room.getWidth()) beside = shorter;
            if (text_style::shownWidth (font, beside) <= (float) room.getWidth())
            {
                g.setColour (chainReadoutCaution ? COL_FLORA_BR : COL_TEXT_SECONDARY);
                text_style::drawText (g, beside, room, juce::Justification::centredRight, false);
                chainReadoutShown = true;
            }
        }
        return;
    }

    auto upper = session.removeFromTop (session.getHeight() / 2);
    auto lower = session;
    auto provenance = captureTimestamp;
    if (captureVersion.isNotEmpty())
        provenance += "  |  v" + captureVersion;
    g.setFont (monoFont (presentationContext(), typography::TextRole::captureMetadata));
    auto statusArea = upper.removeFromLeft (juce::roundToInt (upper.getWidth() * 0.55f));
    text_style::draw (g, (state.isNotEmpty() ? state.trimEnd() + " " : juce::String()) + hypha::display_number::fixedAscii (seconds, 1) + " s  |  ITU-R BS.1770",
                      statusArea, presentationContext(), typography::TextRole::captureMetadata,
                      juce::Justification::centredLeft);
    text_style::draw (g, provenance, upper, presentationContext(),
                      typography::TextRole::captureMetadata,
                      juce::Justification::centredRight);
    const auto metadata = captureMetadata.footerLine();
    if (metadata.isNotEmpty())
    {
        g.setColour (COL_FLORA.withAlpha (0.82f));
        g.setFont (monoFont (presentationContext(), typography::TextRole::captureMetadata));
        text_style::draw (g, metadata, lower, presentationContext(),
                          typography::TextRole::captureMetadata,
                          juce::Justification::centredLeft);
    }
}

void View::paintTime (juce::Graphics& g, juce::Rectangle<int> area)
{
    area.removeFromTop (timeControlsHeight());
    area.reduce (main_frame::inset(), main_frame::inset()); // the page's main window, in its frame
    timeHistoryArea = showRunSummary && target() == ObservationTarget::absolute ? juce::Rectangle<int>() : area;
    if (showRunSummary && target() == ObservationTarget::absolute)
        run_summary::paint (g, area, run_summary::withRunExtras (runSummary, frameAvailable ? &observatoryFrame.meter : nullptr),
                            frameAvailable ? observatoryFrame.meter.sample_rate : 0.0,
                            presentationContext(),
                            frameAvailable ? &observatoryFrame.meter : nullptr, true, &readoutReasons);
    else
        time_snapshot::paint (g, area, timePresentation, selectedScaleMode,
                              presentationContext(), historyRequest().label);
}
}
