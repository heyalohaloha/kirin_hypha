// Included in PluginEditorFeedback.cpp, after the editor declaration.
#if ! KIRIN_HYPHA_PRE_DISPLAY && ! defined (KIRIN_HYPHA_U07Q)
#include "MeasureBackupDialog.h"
#include "MeasureBackupWorker.h"
#include "measure/AutoCurrentAndHistoricalView.h"

bool KirinHyphaEditor::measureBackupUiCurrent() const
{
    return isPost && isVisible() && (getPeer() == nullptr || isShowing())
        && observatoryView.autoPresented() && ! informationBlockedByBlind()
        && measureBackupMode == observatoryView.measureFileModeGeneration()
        && hypha::live_compare::Authority::sameSettledTicket (measureBackupAuthority, processorRef.restoreOrPairTicket());
}

bool KirinHyphaEditor::canPresentPreviousBackup (bool sameScope) const
{
    return hypha::measure_face::auto_display::historicalSlot (sameScope, observatoryView.autoMeasurementActiveForBackupUi(),
        observatoryView.autoCurrentResultForBackupUi(), manualMeasureSaveOwnsView());
}

bool KirinHyphaEditor::historicalBackupScopeCurrent() const
{
    return isPost && isVisible() && (getPeer() == nullptr || isShowing())
        && observatoryView.autoPresented() && ! informationBlockedByBlind()
        && measureBackupReadMode == observatoryView.measureFileModeGeneration()
        && hypha::live_compare::Authority::sameSettledTicket (measureBackupReadAuthority, processorRef.restoreOrPairTicket());
}

bool KirinHyphaEditor::manualMeasureSaveOwnsView() const
{
    return measureFileRequest != 0 || measureFileWorker.busy()
        || measureSaveSheet.isVisible() || measureSavedNotice.isVisible();
}

std::uint64_t KirinHyphaEditor::previousAutoCopyOffer() const
{
    const auto& record = measureBackupHistoricalReceipt;
    return record && hypha::measure_face::auto_display::mayPresentHistoricalCopy (historicalBackupScopeCurrent(),
        manualMeasureSaveOwnsView(), true, false) ? record->choice : 0;
}

bool KirinHyphaEditor::matchingHistoricalCopyVisible (std::uint64_t choice) const
{
    return measureBackupHistoricalNotice.isVisible()
        && hypha::measure_face::auto_display::sameHistoricalCopyOffer (choice, measureBackupHistoricalDisplayed);
}

void KirinHyphaEditor::showPreviousAutoCopy (std::uint64_t offered)
{
    using hypha::measure_face::auto_display::sameHistoricalCopyOffer;
    if (! sameHistoricalCopyOffer (offered, previousAutoCopyOffer())) return;
    if (matchingHistoricalCopyVisible (offered))
    {
        measureBackupHistoricalExplicit = true; // the existing notification may remain over a current result
        return;
    }
    presentHistoricalCopy (true);
}

void KirinHyphaEditor::presentHistoricalCopy (bool byChoice)
{
    if (! measureBackupHistoricalReceipt) return;
    const auto& saved = *measureBackupHistoricalReceipt;
    if (! measureBackupHistoricalNotice.getParentComponent())
    {
        scaleRoot.addChildComponent (measureBackupHistoricalNotice);
        measureBackupHistoricalNotice.onOpen = [this] (const juce::File& file, std::uint64_t ticket)
        {
            const auto scope = historicalBackupScopeCurrent();
            const auto offer = measureBackupHistoricalReceipt ? measureBackupHistoricalReceipt->choice : 0;
            if (! mayKeepHistoricalCopyNotice (scope) || ! matchingHistoricalCopyVisible (offer)) return;
            juce::Component::SafePointer<KirinHyphaEditor> safe (this);
            hypha::measure_open::launchSavedFile (file.getFullPathName().toRawUTF8(), [safe, ticket] (bool accepted)
            {
                juce::MessageManager::callAsync ([safe, ticket, accepted]
                {
                    if (safe == nullptr) return;
                    safe->updateHistoricalBackupNotice();
                    safe->measureBackupHistoricalNotice.complete (ticket, accepted); // the notice stays and says so itself
                });
            });
        };
    }
    measureBackupHistoricalAuto = false;
    measureBackupHistoricalExplicit = byChoice;
    measureBackupHistoricalDisplayed = 0;
    if (measureBackupHistoricalNotice.showForWrite (saved.status, true, saved.destination, saved.receipt))
    {
        measureBackupHistoricalDisplayed = saved.choice;
        measureBackupHistoricalNotice.anchorWithin (scaleRoot.getLocalBounds());
        measureBackupHistoricalNotice.toFront (false);
    }
    else showActionNotice ("Backup unavailable. Reopen Hypha to retry");
}

bool KirinHyphaEditor::mayKeepHistoricalCopyNotice (bool scope) const
{
    return hypha::measure_face::auto_display::mayPresentHistoricalCopy (scope, manualMeasureSaveOwnsView(),
        measureBackupHistoricalExplicit, observatoryView.autoMeasurementActiveForBackupUi()
            || observatoryView.autoCurrentResultForBackupUi());
}

void KirinHyphaEditor::updateHistoricalBackupNotice()
{
    const auto scope = historicalBackupScopeCurrent();
    if (! scope) { hideHistoricalCopyView(); return; }
    const auto offer = measureBackupHistoricalReceipt ? measureBackupHistoricalReceipt->choice : 0;
    if (measureBackupHistoricalNotice.isVisible() && ! matchingHistoricalCopyVisible (offer))
    {
        measureBackupHistoricalNotice.clear();
        measureBackupHistoricalDisplayed = 0;
        measureBackupHistoricalExplicit = false;
    }
    if (! mayKeepHistoricalCopyNotice (scope))
    {
        if (measureBackupHistoricalNotice.isVisible()) measureBackupHistoricalNotice.clear();
        measureBackupHistoricalDisplayed = 0;
        measureBackupHistoricalExplicit = false;
        return; // the chosen copy remains available on return from a normal Save
    }
    if (measureBackupHistoricalNotice.isVisible())
        measureBackupHistoricalNotice.anchorWithin (scaleRoot.getLocalBounds());
    else if (measureBackupHistoricalAuto && measureBackupHistoricalReceipt)
        presentHistoricalCopy (false);
    else
        measureBackupHistoricalExplicit = false; // closing the historical notice never opens it again by itself
}

void KirinHyphaEditor::hideHistoricalCopyView()
{
    if (measureBackupHistoricalNotice.isVisible()) measureBackupHistoricalNotice.clear();
    measureBackupHistoricalDisplayed = 0;
    measureBackupHistoricalReceipt.reset(); // not a file operation
    measureBackupHistoricalAuto = measureBackupHistoricalExplicit = false;
}

void KirinHyphaEditor::serviceMeasureBackupUi()
{
    using namespace hypha::measure_backup;
    if (measureBackupUi)
        if (const auto done = measureBackupUi->take(); done)
        {
            if (done->action == Worker::Action::scan)
            {
                const auto current = measureBackupUiCurrent();
                const auto occupied = ! canPresentPreviousBackup (current);
                const auto alreadySaved = current && ! occupied && ! done->tag.empty()
                    && processorRef.autoBackupWritten (processorRef.measureFilePresentation());
                const auto disposition = recoveryScan (current, occupied, ! done->tag.empty(), alreadySaved);
                if (disposition == RecoveryScan::defer) measureBackupScanned = false;
                else if (disposition == RecoveryScan::offer) offerPreviousMeasureBackup (done->tag);
            }
            else if (done->action == Worker::Action::recover)
            {
                const auto selected = std::exchange (measureBackupExplicitDestination, juce::File {});
                if (selected != juce::File {} && selected == done->destination)
                {
                    const auto state = done->files == Receipt::both ? KIRIN_MEASURE_FILE_WRITTEN
                        : done->files == Receipt::jsonOnly ? KIRIN_MEASURE_FILE_JSON_ONLY : KIRIN_MEASURE_FILE_IO_FAILED;
                    if (done->check.publicationUncertain)
                    {
                        if (canPresentPreviousBackup (historicalBackupScopeCurrent()))
                            showActionNotice (hypha::measure_open::SavedResultNotice::missingReceiptText);
                    }
                    else if (hypha::measure_open::SavedResultNotice::reportedSave (state, true) && done->check.jsonDigest)
                    {
                        measureBackupHistoricalReceipt = HistoricalCopyNotice { selected, done->check,
                            static_cast<std::uint8_t> (state), ++measureBackupHistoricalChoice };
                        measureBackupHistoricalAuto = true;
                    }
                    else if (canPresentPreviousBackup (historicalBackupScopeCurrent()))
                        showActionNotice ("Backup unavailable. Reopen Hypha to retry");
                }
                else if (selected != juce::File {} && canPresentPreviousBackup (measureBackupUiCurrent()))
                    showActionNotice ("Backup unavailable. Reopen Hypha to retry");
            }
            else if (measureBackupUiCurrent() && done->action == Worker::Action::discard)
                showActionNotice (hypha::measure_backup::canRecover (done->files)
                    ? "Local measurement backup discarded" : "Backup unavailable. Reopen Hypha to retry");
        }

    updateHistoricalBackupNotice();
    if (! isPost || ! isVisible() || (getPeer() && ! isShowing()) || ! observatoryView.autoPresented()
        || informationBlockedByBlind() || measureFileRequest || measureFileWorker.busy()) return;
    const auto token = processorRef.measureFilePresentation();
    if (token != measureBackupNoticeToken && processorRef.autoBackupWritten (token))
    {
        measureBackupNoticeToken = token;
        showActionNotice ("Measurement backup saved");
    }
    else if (token != measureBackupNoticeToken && processorRef.autoBackupFailed (token))
    {
        measureBackupNoticeToken = token;
        showActionNotice (hypha::i18n::tr ("Measurement backup could not be confirmed. Save the result to another writable folder."));
    }
    if (measureBackupScanned || ! canPresentPreviousBackup (true)) return;
    measureBackupMode = observatoryView.measureFileModeGeneration();
    measureBackupAuthority = processorRef.restoreOrPairTicket();
    if (! measureBackupUiCurrent()) return;
    if (! measureBackupUi) measureBackupUi = std::make_shared<Worker>();
    measureBackupScanned = measureBackupUi->scan (processorRef.autoBackupTags());
}

void KirinHyphaEditor::offerPreviousMeasureBackup (const std::string& tag)
{
    if (measureBackupDialog != nullptr || ! canPresentPreviousBackup (measureBackupUiCurrent())) return;
    using hypha::i18n::tr;
    measureBackupDialog = hypha::measure_backup_dialog::create (*this);
    const juce::Component::SafePointer<juce::AlertWindow> dialog (measureBackupDialog.get());
    juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    const auto offeredMode = measureBackupMode, offeredAuthority = measureBackupAuthority;
    hypha::dialog::ask (*measureBackupDialog, *this, juce::ModalCallbackFunction::create (
        [safe, dialog, tag, offeredMode, offeredAuthority] (int result)
    {
        if (safe == nullptr || dialog == nullptr || safe->measureBackupDialog.get() != dialog.getComponent()) return;
        safe->measureBackupDialog.reset();
        if (offeredMode != safe->measureBackupMode || offeredAuthority != safe->measureBackupAuthority
            || ! safe->canPresentPreviousBackup (safe->measureBackupUiCurrent())) return;
        if (result == 2)
        {
            if (! safe->measureBackupUi->discard (tag, safe->processorRef.autoBackupTags()))
                safe->showActionNotice ("Backup unavailable. Reopen Hypha to retry");
            return;
        }
        if (result != 1) return;
        const auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        safe->measureBackupChooser = std::make_unique<juce::FileChooser> (tr ("Save a copy"),
            folder.getChildFile ("Hypha-MEASURE-Recovered.hyphameasure"), "*.hyphameasure", true, false, safe.getComponent());
        safe->measureBackupChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
            [safe, tag, offeredMode, offeredAuthority] (const juce::FileChooser& chooser)
            {
                if (safe == nullptr || offeredMode != safe->measureBackupMode || offeredAuthority != safe->measureBackupAuthority
                    || ! safe->canPresentPreviousBackup (safe->measureBackupUiCurrent())
                    || chooser.getResult() == juce::File {}) return;
                const auto destination = hypha::measure_file::withResultExtension (chooser.getResult());
                if (! safe->measureBackupUi->recover (tag, destination, safe->processorRef.autoBackupTags()))
                {
                    safe->showActionNotice ("Backup unavailable. Reopen Hypha to retry");
                    return;
                }
                safe->measureBackupReadMode = offeredMode;
                safe->measureBackupReadAuthority = offeredAuthority;
                safe->measureBackupExplicitDestination = destination;
                safe->measureBackupHistoricalReceipt.reset();
                safe->measureBackupHistoricalAuto = safe->measureBackupHistoricalExplicit = false;
                safe->measureBackupHistoricalNotice.clear();
            });
    }));
}

// The editor went away before an answer: nothing was chosen, so the next view offers it again.
void KirinHyphaEditor::closeMeasureBackupDialog()
{
    if (measureBackupDialog == nullptr) return;
    const auto unanswered = std::move (measureBackupDialog);
    unanswered->exitModalState (0);
    measureBackupScanned = false;
}
#else
void KirinHyphaEditor::closeMeasureBackupDialog() {}
std::uint64_t KirinHyphaEditor::previousAutoCopyOffer() const { return 0; }
void KirinHyphaEditor::showPreviousAutoCopy (std::uint64_t) {}
#endif
