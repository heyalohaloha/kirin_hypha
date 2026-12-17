#include "PluginEditor.h"
#include "HyphaLanguage.h"
#include "HyphaMeasureLocalFile.h"
#include "HyphaMeasureOpenPlatform.h"

void KirinHyphaEditor::showToast (const juce::String& msg)
{
    automaticPairNotice = false;
    comparisonNoticeReason = KIRIN_COMPARISON_REASON_NONE;
    toastUntil = nowSecs() + 3.0; // TOAST_DURATION_SECS
    toastText = msg;
    updateFeedback (nowSecs(), false, {});
}

// A change Hypha made by itself says why, but never over a user's notice or a persistent error, and it
// is withdrawn when the change is undone (showing false).
void KirinHyphaEditor::showAutomaticNotice (const juce::String& text, bool showing)
{
    if (! showing)
    {
        pendingAutomaticNotices.removeString (text);
        if (toastText == text && text.isNotEmpty())
        {
            toastText.clear();
            toastUntil = 0.0;
            updateFeedback (nowSecs(), false, {});
        }
        return;
    }
    if (text.isEmpty()) return;
    // Hold the change until the notice line is free and a Blind screen no longer owns it.
    if (feedbackRead && pendingAutomaticNotices.isEmpty() && automaticNoticeMayShow()
        && (shownNotice.isEmpty() || shownNotice == text))
    {
        showToast (text);
    }
    else pendingAutomaticNotices.addIfNotAlreadyThere (text);
}

bool KirinHyphaEditor::automaticNoticeMayShow() const
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    return ! blindRunning();
   #else
    return true;
   #endif
}


void KirinHyphaEditor::cancelMeasureResultFile()
{
    const auto request = measureFileRequest;
    measureFileRequest = measureFileChosenPresentation = 0;
    if (request != 0) processorRef.cancelMeasureFile (request);
    measureFileChooser.reset();
}

void KirinHyphaEditor::pinMeasureAbResult (std::uint64_t token, std::uint8_t slot)
{
    if (informationBlockedByBlind()) return;
    if (! processorRef.pinMeasureAbResponse (token, slot))
    {
        showActionNotice ("This result is already pinned or no longer displayed");
        return;
    }
    KirinMeasureAbView frame {};
    const auto next = processorRef.measureAbResponseToken();
    const auto state = processorRef.readMeasureAbResponse (frame);
    observatoryView.setMeasureAb (next, frame, state);
}

void KirinHyphaEditor::configureMeasureSavedNotice()
{
    if (! isPost) return;
    scaleRoot.addChildComponent (measureSavedNotice);
    measureSavedNotice.onOpen = [this] (const juce::File& file, std::uint64_t ticket)
    {
        layoutMeasureSavedNotice();
        if (! measureSavedNotice.isVisible()) return;
        juce::Component::SafePointer<KirinHyphaEditor> safe (this);
        hypha::measure_open::launchSavedFile (file.getFullPathName().toRawUTF8(), [safe, ticket] (bool opened)
        {
            juce::MessageManager::callAsync ([safe, ticket, opened]
            {
                if (safe == nullptr) return;
                safe->layoutMeasureSavedNotice();
                safe->measureSavedNotice.complete (ticket, opened);
            });
        });
    };
}

void KirinHyphaEditor::layoutMeasureSavedNotice()
{
    if (! measureSavedNotice.isVisible()) return;
    if (! isVisible() || (getPeer() != nullptr && ! isShowing())
        || ! observatoryView.measurePanelVisible() || informationBlockedByBlind()
        || observatoryView.measureFileModeGeneration() != measureSavedModeGeneration)
    {
        measureSavedNotice.clear();
        return;
    }
    measureSavedNotice.anchorWithin (scaleRoot.getLocalBounds());
}

void KirinHyphaEditor::chooseMeasureResultFile (std::uint64_t presentation)
{
    const auto showing = isVisible() && (getPeer() == nullptr || isShowing());
    if (! isPost || ! showing || ! observatoryView.acceptsMeasureFilePresentation (presentation)
        || measureFileRequest != 0 || informationBlockedByBlind()) return;
    measureSavedNotice.clear();
    const auto modeGeneration = observatoryView.measureFileModeGeneration();
    const bool automatic = observatoryView.autoPresented();
    std::uint64_t request = 0;
    const auto prepared = processorRef.prepareMeasureFile (presentation, request);
    if (prepared != KIRIN_MEASURE_FILE_PREPARED || request == 0)
    {
        if (prepared == KIRIN_MEASURE_FILE_TOO_LARGE)
            showActionNotice ("This measurement exceeds the JSON export size limit");
        else if (prepared == KIRIN_MEASURE_FILE_STALE)
            showActionNotice ("The displayed measurement is no longer available to save");
        else
            showActionNotice ("The measurement could not be prepared for export");
        return;
    }
    measureFileRequest = request;
    measureFileChosenPresentation = presentation;
    const auto name = "Hypha-MEASURE-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
    const auto* extension = hypha::measure_file::resultExtension;
    const auto destination = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getNonexistentChildFile (name, extension, true);
    measureFileChooser = std::make_unique<juce::FileChooser> (
        hypha::i18n::tr (automatic ? "Save AUTO as JSON and CSV" : "Save the measurement result"),
        destination, juce::String ("*") + extension, true);
    juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    measureFileChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                       | juce::FileBrowserComponent::canSelectFiles,
                                    [safe, request, presentation, modeGeneration, automatic] (const juce::FileChooser& chooser)
    {
        if (safe == nullptr || safe->measureFileRequest != request) return;
        const auto selected = chooser.getResult();
        safe->measureFileRequest = safe->measureFileChosenPresentation = 0;
        // A native dialog may call back before the editor's hidden-state timer.
        const auto showing = safe->isVisible() && (safe->getPeer() == nullptr || safe->isShowing());
        if (selected == juce::File {} || ! showing
            || ! safe->observatoryView.acceptsMeasureFilePresentation (presentation)
            || safe->observatoryView.measureFileModeGeneration() != modeGeneration
            || safe->informationBlockedByBlind())
        {
            safe->processorRef.cancelMeasureFile (request);
            return;
        }
        if (safe->processorRef.measureFilePresentation() != presentation)
        {
            safe->processorRef.cancelMeasureFile (request);
            safe->showActionNotice ("The displayed measurement is no longer available to save");
            return;
        }
        const auto path = hypha::measure_file::withResultExtension (selected);
        const auto result = safe->processorRef.writeMeasureFile (request, presentation, path);
        safe->measureSavedModeGeneration = modeGeneration;
        if (safe->measureSavedNotice.showForWrite (result, automatic, path))
        {
            safe->layoutMeasureSavedNotice();
            safe->measureSavedNotice.toFront (false);
        }
        else
            safe->showActionNotice (hypha::measure_file::writeNotice (result, automatic));
    });
}
