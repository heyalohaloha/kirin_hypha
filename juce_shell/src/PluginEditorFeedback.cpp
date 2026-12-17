#include "PluginEditor.h"
#include "HyphaLanguage.h"
#include "HyphaMeasureLocalFile.h"
#include "HyphaMeasureOpenPlatform.h"

namespace
{
juce::File defaultMeasureDestination (bool automatic)
{
    const auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    if (! dir.isDirectory()) return {};
    const auto name = "Hypha-MEASURE-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
    for (int i = 0; i < 1000; ++i)
    {
        const auto suffix = i == 0 ? juce::String {} : "-" + juce::String (i);
        const auto path = dir.getChildFile (name + suffix + hypha::measure_file::resultExtension);
        const auto table = path.withFileExtension ("csv");
        if (! path.exists() && ! path.isSymbolicLink()
            && (! automatic || (! table.exists() && ! table.isSymbolicLink()))) return path;
    }
    return {};
}
}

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
    measureSaveSheet.dismiss();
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
    scaleRoot.addChildComponent (measureSaveSheet);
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
    const auto visible = isVisible() && (getPeer() == nullptr || isShowing())
        && observatoryView.measurePanelVisible() && ! informationBlockedByBlind();
    if (measureSaveSheet.isVisible())
    {
        if (! visible) cancelMeasureResultFile();
        else { measureSaveSheet.setBounds (scaleRoot.getLocalBounds()); measureSaveSheet.toFront (false); }
    }
    if (! measureSavedNotice.isVisible()) return;
    if (! visible || observatoryView.measureFileModeGeneration() != measureSavedModeGeneration)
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
    const auto destination = defaultMeasureDestination (automatic);
    juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    const auto complete = [safe, request, presentation, modeGeneration, automatic] (const juce::File& path)
    {
        if (safe != nullptr) safe->completeMeasureResultFile (request, presentation, modeGeneration, automatic, path);
    };
    measureSaveSheet.onDefault = [complete, destination] { if (destination != juce::File {}) complete (destination); };
    measureSaveSheet.onCancel = [complete] { complete (juce::File {}); };
    measureSaveSheet.onChoose = [safe, request, complete, destination, automatic]
    {
        if (safe == nullptr || safe->measureFileRequest != request || ! safe->measureSaveSheet.isVisible()) return;
        safe->measureSaveSheet.dismiss();
        const auto* extension = hypha::measure_file::resultExtension;
        safe->measureFileChooser = std::make_unique<juce::FileChooser> (
            hypha::i18n::tr (automatic ? "Save AUTO as JSON and CSV" : "Save the measurement result"),
            destination, juce::String ("*") + extension, true, false, safe.getComponent());
        safe->measureFileChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                               | juce::FileBrowserComponent::canSelectFiles,
            [complete] (const juce::FileChooser& chooser) { complete (chooser.getResult()); });
    };
    measureSaveSheet.present (scaleRoot.getLocalBounds(), destination, automatic);
}

void KirinHyphaEditor::completeMeasureResultFile (std::uint64_t request, std::uint64_t presentation,
                                                  std::uint64_t modeGeneration, bool automatic,
                                                  const juce::File& selected)
{
    if (measureFileRequest != request || ! request) return;
    measureFileRequest = measureFileChosenPresentation = 0;
    measureSaveSheet.dismiss();
    // Both the one-click path and the native chooser must keep the original result ticket.
    const auto showing = isVisible() && (getPeer() == nullptr || isShowing());
    if (selected == juce::File {} || ! showing
        || ! observatoryView.acceptsMeasureFilePresentation (presentation)
        || observatoryView.measureFileModeGeneration() != modeGeneration || informationBlockedByBlind())
    {
        processorRef.cancelMeasureFile (request);
        return;
    }
    if (processorRef.measureFilePresentation() != presentation)
    {
        processorRef.cancelMeasureFile (request);
        showActionNotice ("The displayed measurement is no longer available to save");
        return;
    }
    const auto path = hypha::measure_file::withResultExtension (selected);
    const auto result = processorRef.writeMeasureFile (request, presentation, path);
    measureSavedModeGeneration = modeGeneration;
    if (measureSavedNotice.showForWrite (result, automatic, path))
    {
        layoutMeasureSavedNotice();
        measureSavedNotice.toFront (false);
    }
    else showActionNotice (hypha::measure_file::writeNotice (result, automatic));
}
