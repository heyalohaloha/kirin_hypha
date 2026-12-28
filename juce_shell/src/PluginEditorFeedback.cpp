#include "HyphaMeasureSaveRequestState.h"
#include "PluginEditor.h"
#include "HyphaFaultSources.h"
#if ! KIRIN_HYPHA_PRE_DISPLAY
 #include "HyphaReferenceFault.h"
 #include "app_compare/AppCompareOsSupport.h"
#endif
#include "HyphaLanguage.h"
#include "HyphaMeasureLocalFile.h"
#include "HyphaMeasureOpenPlatform.h"
#include "MeasureBackupEditorService.h"
void KirinHyphaEditor::showToast (const juce::String& msg) { showToast (msg, {}); }
void KirinHyphaEditor::showToast (const juce::String& msg, hypha::live_compare_ui::NamedMatchToastScope scope)
{
    namedMatchToastScope = scope;
    automaticPairNotice = false; noticeAfterRefusal.clear(); // a newer notice replaces a waiting one
    comparisonNoticeReason = KIRIN_COMPARISON_REASON_NONE;
    toastUntil = nowSecs() + 3.0; // TOAST_DURATION_SECS
    toastText = msg;
    auto& notices = feedbackStrip.faults;
    using Id = hypha::fault::Id;
    notices.report (hypha::fault::trigger (msg), nowSecs());
    if (msg == "Capture attached to Work") notices.resolved (Id::attach);
    if (msg == "Measurement backup saved") notices.resolved (Id::backup);
    if (msg == "Capture saved") notices.resolved ({ Id::write, hypha::fault::Operation::image });
    updateFeedback (nowSecs(), false, {});
}

std::optional<unsigned> hypha::observatory::View::faultEndCause() const
{
    if (measurement.active()) return {};
    if (autoPresented())
    {
        if (measurement.automatic.endedOnItsOwn()) return measurement.automatic.endCause;
        return {};
    }
    const auto& signal = measurement.signal;
    if (signal.takeInterrupted && (signal.endCause || (signal.results.empty()
        && (signal.status.isEmpty() || signal.status == "STOP")))) return signal.endCause;
    return {};
}

void KirinHyphaEditor::observeFaults (const juce::String& persistent)
{
    using namespace hypha::fault;
    using Source = Notices::Source;
    auto& notices = feedbackStrip.faults;
    auto producer = fromNotice (persistent);
    if (producer == Id::none || producer == Id::record)
    {
        const auto footer = fromNotice (observatoryView.footerStatus());
        if (footer != Id::none) producer = footer;
    }
    notices.observe (Source::producer, producer);
    notices.observe (Source::metric, observatoryView.hybridVuVisible() && observatoryView.metricFaceActive()
        ? metricFailure (observatoryView.displayedMetric(), observatoryView.metricFaceSelection()) : Id::none);
    const bool defaulted = isPost && observatoryView.measurePanelVisible() && processorRef.restoredMeasureModeDefaulted();
    notices.observe (Source::restore, processorRef.projectStateCouldNotBeRead() ? Id::project : defaulted ? Id::restore : Id::none);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    const bool visible = isPost && ! informationBlockedByBlind();
    Id measured = Id::none;
    if (visible && observatoryView.faultMeasurementVisible())
    {
        const auto cause = observatoryView.faultEndCause();
        measured = measurement (observatoryView.faultBlock(), cause.value_or (0));
        if (measured == Id::none && ((cause && ! *cause)
            || (observatoryView.measureResponsePresented() && processorRef.measureViewState() == KIRIN_MEASURE_VIEW_FAILED)))
            measured = Id::interrupted;
    }
    notices.observeMeasurement (measured, nowSecs(), observatoryView.faultPairReady());
    const bool reference = visible && (referenceView.isVisible() || referenceAccessView.isVisible());
    Id app = Id::none;
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL)
    static const bool supported = hypha::app_compare::appCaptureOsSupported();
    if (reference) app = appFailure (referenceAppEntry.presented (processorRef.postAppSnapshot()), supported);
   #endif
    notices.observe (Source::app, app);
    notices.observe (Source::reference, visible && referenceView.isVisible() && app == Id::none && ! referenceView.getBounds().isEmpty()
        ? referenceFailure (referenceView.state()) : Id::none);
   #endif
}

juce::String KirinHyphaEditor::scopedMatchToastText()
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (namedMatchToastScope)
    {
        using namespace hypha::live_compare_ui;
        const auto before = processorRef.liveComparePlaybackRun();
        const auto beforeStatus = processorRef.liveCompareStatus();
        const auto transport = observeComparisonTransport (processorRef);
        const auto latest = processorRef.liveCompareStatus();
        const auto after = processorRef.liveComparePlaybackRun();
        const auto visible = isPost && beforeStatus.active && latest.active && ! latest.finishing && ! latest.interrupted
            && beforeStatus.sessionGeneration == latest.sessionGeneration && ! informationBlockedByBlind()
            && ! processorRef.candidateCompareActive() && processorRef.referenceOutputSlot() == 0;
        const bool timingPreparing = beforeStatus.timingReentryPending || latest.timingReentryPending;
        const auto view = namedMatchToastView (namedMatchToastScope, visible, latest.sessionGeneration, before, after, transport, timingPreparing);
        if (view == NamedMatchToastView::detailed)
            return hypha::live_compare::namedSignalNotice (namedMatchToastScope.hint);
        if (view == NamedMatchToastView::retire)
        { namedMatchToastScope = {}; toastUntil = 0.; toastText.clear(); }
        else namedMatchToastScope.detailStillCurrent = false; // cannot reappear after uncertainty
    }
   #endif
    return toastText;
}

// A change Hypha made by itself says why, but never over a user's notice or a persistent error, and it
// is withdrawn when the change is undone (showing false).
void KirinHyphaEditor::showAutomaticNotice (const juce::String& text, bool showing)
{
    if (! showing)
    {
        feedbackStrip.faults.resolved (hypha::fault::trigger (text));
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
        showActionRefusal ("Already pinned, or the view changed. Check the displayed result");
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
    measureSavedNotice.mayReveal = [this]
    {
        layoutMeasureSavedNotice();
        return measureSavedNotice.isVisible() && ! informationBlockedByBlind();
    };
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
                safe->measureSavedNotice.complete (ticket, opened); // the notice stays and says so itself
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
    if (! visible || observatoryView.measureFileModeGeneration() != measureSavedModeGeneration
        || ! hypha::live_compare::Authority::sameSettledTicket (measureSavedAuthority, processorRef.restoreOrPairTicket()))
    {
        measureSavedNotice.clear();
        return;
    }
    measureSavedNotice.keepClearOf (scaleRoot.getLocalArea (&observatoryView, observatoryView.resultSheetButtons()));
    measureSavedNotice.anchorWithin (scaleRoot.getLocalBounds());
}

void KirinHyphaEditor::chooseMeasureResultFile (std::uint64_t presentation)
{
    const auto showing = isVisible() && (getPeer() == nullptr || isShowing());
    using hypha::measure_file::SavePress;
    if (isPost && showing && measureFileWorker.busy()) showActionNotice ("Saving the result. Wait until it finishes.");
    const auto press = hypha::measure_file::savePress (isPost, showing,
        informationBlockedByBlind(), measureFileRequest != 0 || measureFileWorker.busy(),
        observatoryView.acceptsMeasureFilePresentation (presentation));
    if (press == SavePress::ignore) return;
    if (press == SavePress::stale)
    {
        showActionRefusal ("Not saved: the display changed. Save again.");
        return;
    }
    measureSavedNotice.clear();
    const auto modeGeneration = observatoryView.measureFileModeGeneration();
    const auto authority = processorRef.restoreOrPairTicket();
    if (! hypha::live_compare::Authority::sameSettledTicket (authority, processorRef.restoreOrPairTicket()))
    {
        showActionRefusal ("Not saved: the display changed. Save again.");
        return;
    }
    const auto mode = observatoryView.measureFileModeForPresentation (presentation);
    if (mode > 2u) { showActionRefusal ("Not saved: the display changed. Save again."); return; }
    const bool automatic = mode == 0u;
    std::uint64_t request = 0;
    const auto prepared = processorRef.prepareMeasureFile (presentation, request);
    if (prepared != KIRIN_MEASURE_FILE_PREPARED || request == 0)
    {
        if (prepared == KIRIN_MEASURE_FILE_TOO_LARGE)
            showActionRefusal ("This measurement exceeds the JSON export size limit");
        else if (prepared == KIRIN_MEASURE_FILE_STALE)
            showActionRefusal ("Not saved: the display changed. Save again.");
        else
            showActionRefusal ("Export failed. Try saving again.");
        return;
    }
    measureFileRequest = request;
    measureFileChosenPresentation = presentation;
    const auto destination = hypha::measure_file::defaultMeasureDestination (
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
        juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S"), mode);
    juce::Component::SafePointer<KirinHyphaEditor> safe (this);
    const auto complete = [safe, request, presentation, modeGeneration, authority, automatic] (const juce::File& path)
    {
        if (safe != nullptr) safe->completeMeasureResultFile (request, presentation, modeGeneration, authority, automatic, path);
    };
    measureSaveSheet.onDefault = [complete, destination] { if (destination != juce::File {}) complete (destination); };
    measureSaveSheet.onCancel = [complete] { complete (juce::File {}); };
    measureSaveSheet.onChoose = [safe, request, complete, destination, automatic]
    {
        if (safe == nullptr || safe->measureFileRequest != request || ! safe->measureSaveSheet.isVisible()) return;
        safe->measureSaveSheet.dismiss();
        const auto* extension = hypha::measure_file::resultExtension;
        safe->measureFileChooser = std::make_unique<juce::FileChooser> (
            hypha::i18n::tr (automatic ? "Save AUTO result (.hyphameasure and .csv)" : "Save the measurement result"),
            destination, juce::String ("*") + extension, true, false, safe.getComponent());
        safe->measureFileChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                               | juce::FileBrowserComponent::canSelectFiles,
            [complete] (const juce::FileChooser& chooser) { complete (chooser.getResult()); });
    };
    measureSaveSheet.present (scaleRoot.getLocalBounds(), destination, automatic);
}
void KirinHyphaEditor::completeMeasureResultFile (std::uint64_t request, std::uint64_t presentation,
                                                  std::uint64_t modeGeneration, std::uint64_t authority, bool automatic,
                                                  const juce::File& selected)
{
    if (measureFileRequest != request || ! request) return;
    measureFileRequest = measureFileChosenPresentation = 0;
    measureSaveSheet.dismiss();
    if (! hypha::live_compare::Authority::sameSettledTicket (authority, processorRef.restoreOrPairTicket()))
    {
        processorRef.cancelMeasureFile (request);
        if (selected != juce::File {})
            showActionRefusal ("Not saved: the display changed. Save again.");
        return; // never dispatch the old ticket into the newly read project state
    }
    // Both the one-click path and the native chooser must keep the original result ticket.
    const auto showing = isVisible() && (getPeer() == nullptr || isShowing());
    const auto sameVisibleSound = [&]
    {
        return showing && selected != juce::File {} && ! automatic
            && processorRef.measureModePreference() == 1u && observatoryView.measurePanelVisible()
            && observatoryView.measureFileModeGeneration() == modeGeneration && ! informationBlockedByBlind();
    };
    if (selected == juce::File {} || ! showing
        || ! observatoryView.acceptsMeasureFilePresentation (presentation)
        || observatoryView.measureFileModeGeneration() != modeGeneration || informationBlockedByBlind())
    {
        processorRef.cancelMeasureFile (request);
        if (sameVisibleSound()) showActionRefusal (hypha::i18n::tr (hypha::measure_file::soundSaveStale));
        return;
    }
    if (processorRef.measureFilePresentation() != presentation)
    {
        processorRef.cancelMeasureFile (request);
        showActionRefusal (sameVisibleSound() ? hypha::i18n::tr (hypha::measure_file::soundSaveStale)
                                            : "Not saved: the display changed. Save again.");
        return;
    }
    const auto path = hypha::measure_file::withResultExtension (selected);

    hypha::measure_file::FrozenMeasureFile frozen;
    const auto state = processorRef.freezeMeasureFile (request, presentation, frozen);
    if (state == KIRIN_MEASURE_FILE_WRITTEN
        && hypha::live_compare::Authority::sameSettledTicket (authority, processorRef.restoreOrPairTicket())
        && measureFileWorker.submit ({path, modeGeneration, authority, automatic, sameVisibleSound(), presentation}, std::move (frozen)))
        return; // the worker/real receipt is the only source of a saved notice
    feedbackStrip.failedSave = presentation;
    if (hypha::live_compare::Authority::sameSettledTicket (authority, processorRef.restoreOrPairTicket()))
        showActionRefusal (sameVisibleSound() && state == KIRIN_MEASURE_FILE_STALE
            ? hypha::i18n::tr (hypha::measure_file::soundSaveStale)
            : hypha::measure_file::writeNotice (state == KIRIN_MEASURE_FILE_WRITTEN
                ? KIRIN_MEASURE_FILE_IO_FAILED : state, automatic));
}

void KirinHyphaEditor::serviceMeasureFileWrite()
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY && ! defined (KIRIN_HYPHA_U07Q)
    serviceMeasureBackupUi();
   #endif
    // The answer waits in the worker while nobody can read it (a hidden window, BLIND).
    if (! isVisible() || (getPeer() != nullptr && ! isShowing()) || informationBlockedByBlind()) return;
    auto done = measureFileWorker.take();
    if (! done) return;
    const auto& intent = done->intent;
    // A confirmed write is reported even after the mode, tab or pair moved on; only its notice differs.
    const bool moved = ! observatoryView.measurePanelVisible()
        || intent.modeGeneration != observatoryView.measureFileModeGeneration()
        || ! hypha::live_compare::Authority::sameSettledTicket (intent.authority, processorRef.restoreOrPairTicket());
    if (moved && done->code == KIRIN_MEASURE_FILE_WRITTEN && ! done->receipt.publicationUncertain)
    { noteMeasureFileSaved (intent); showActionNotice (hypha::measure_file::writeNotice (done->code, intent.automatic)); return; }
    if (done->receipt.publicationUncertain)
    {
        showActionRefusal (hypha::i18n::tr (hypha::measure_open::SavedResultNotice::missingReceiptText));
        return;
    }
    if (! moved && (done->occupied || (done->destinationIssue && hypha::measure_file::isNameTaken (done->destinationIssue))))
    {
        measureSavedModeGeneration = intent.modeGeneration;
        measureSavedAuthority = intent.authority;
        measureSavedNotice.showRefused(); // stays until Close; three seconds were too short to read
        layoutMeasureSavedNotice();
        measureSavedNotice.toFront (false);
        return;
    }
    feedbackStrip.failedSave = intent.presentation; // offered again only while that save has failed
    if (done->destinationIssue)
    {
        showActionRefusal (hypha::i18n::tr (done->destinationIssue));
        return;
    }
    measureSavedModeGeneration = intent.modeGeneration;
    measureSavedAuthority = intent.authority;
    if (! moved && measureSavedNotice.showForWrite (done->code, intent.automatic, intent.destination, done->receipt))
    {
        if (done->code == KIRIN_MEASURE_FILE_WRITTEN) noteMeasureFileSaved (intent);
        else { feedbackStrip.faults.resolvedSave(); if (intent.sound) observatoryView.markFinishedSoundSaved (intent.presentation); }
        layoutMeasureSavedNotice();
        measureSavedNotice.toFront (false);
    }
    else if (! moved && hypha::measure_open::SavedResultNotice::reportedSave (done->code, intent.automatic))
        showActionRefusal (hypha::i18n::tr (hypha::measure_open::SavedResultNotice::missingReceiptText));
    else if (intent.sound)
        showActionRefusal (hypha::i18n::tr (hypha::measure_file::soundSaveFailure (done->code,
            intent.destination.hasFileExtension (hypha::measure_file::resultExtension), done->occupied)));
    else showActionRefusal (hypha::measure_file::writeNotice (done->code, intent.automatic));
}

#if ! KIRIN_HYPHA_PRE_DISPLAY
// 2026-10-04（状態の表示はどの画面でも左下に）：足元の段があるとき（150% 以上）は、REF の状態の行もほかの
// 画面と同じ足元の左（LIVE／HOLD の場所）に出し、REF の中の 1 段を図に回す。知らせ（通知・Recording など）が出ている
// あいだは知らせを出し、状態の行は隠すだけで図の高さは変えない。ただし承認・VERSION BLIND のボタンがあるときは、
// どちらも隠さないよう行を REF の一番下へ戻す。足元の段が無い 100%・125% は REF の一番下。
// 計測の更新ごとに呼ばれるので、置き場所・大きさ・見え方が変わったときだけ前に出す（描き直しは REF の setState）。
void KirinHyphaEditor::placeReferenceStatus()
{
    if (! isPost) return;
    auto& strip = referenceView.footerStatusStrip();
    if (! referenceView.isVisible()) // measuring its text for a page nobody sees costs more than drawing the meters
    {
        if (strip.getParentComponent() != &referenceView) strip.setVisible (false);
        return;
    }
    const auto footer = observatoryView.statusStripBounds();
    const bool feedbackShown = observatoryView.feedback().isNotEmpty();
    const bool footerMode = ! observatoryView.statusStripFolded() && ! footer.isEmpty() && ! referenceView.wantsReferenceStatusInPanel()
                         && ! referenceView.footerWouldCutStatus (footer)
                         && ! (referenceView.state().separateComparisons && (referenceView.state().comparisonSlot == 1
                                                                        || referenceView.state().comparisonSlot == 2))
                         && ! (feedbackShown && referenceView.statusRowHasControls());
    referenceView.setStatusInFooter (footerMode);
    if (footerMode)
    {
        const bool moved = strip.getParentComponent() != &scaleRoot;
        if (moved) scaleRoot.addChildComponent (strip);
        strip.setInFooter (true);
        // APP over the whole Reference page: its rows say what APP waits for, and B's line there read as APP's fault.
        const bool covered = referenceView.getBounds().isEmpty();
        const bool shown = referenceView.isVisible() && ! covered && ! feedbackShown && ! referenceView.statusRowConcealed();
        const bool changed = moved || strip.getBounds() != footer || strip.isVisible() != shown;
        strip.setBounds (footer);
        strip.setVisible (shown);
        if (shown && changed) { strip.resized(); strip.toFront (false); } // its layout counts only what is visible
    }
    else if (strip.getParentComponent() != &referenceView)
    {
        referenceView.addChildComponent (strip);
        referenceView.resized();
    }
}
#endif

void KirinHyphaEditor::saveDiagnosticCode (hypha::fault::Id id)
{
    if (! hypha::fault::find (id) || diagnosticChooser) return;
    diagnosticChooser = std::make_unique<juce::FileChooser> (hypha::i18n::tr ("Save diagnostic code"),
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Hypha.txt"),
        "*.txt", true, false, this);
    diagnosticChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<KirinHyphaEditor> (this), id] (const juce::FileChooser& chooser)
        {
            if (! safe) return;
            const auto selected = chooser.getResult();
            safe->diagnosticChooser.reset();
            if (selected == juce::File {} || safe->informationBlockedByBlind()) return;
            const auto path = selected.getFileExtension().isEmpty() ? selected.withFileExtension ("txt") : selected;
            if (path.exists() || path.isSymbolicLink() || ! path.hasFileExtension ("txt"))
            {
                safe->showRefusal ("Choose a new .txt file.");
                return;
            }
            const auto stage = hypha::storage::temporarySibling (path);
            if (hypha::storage::write_guard::permitMutation (path) && hypha::storage::write_guard::permitMutation (stage))
            {
                juce::TemporaryFile temporary (path, stage);
                if (hypha::storage::writeText (stage, hypha::fault::find (id)->code)
                    && hypha::measure_file::installWithoutReplace (stage, path))
                {
                    safe->feedbackStrip.faults.resolved ({ hypha::fault::Id::write, hypha::fault::Operation::diagnostic });
                    safe->showToast ("Diagnostic code saved");
                    return;
                }
            }
            safe->feedbackStrip.faults.report ({ hypha::fault::Id::write, hypha::fault::Operation::diagnostic }, safe->nowSecs());
        });
}
juce::String KirinHyphaEditor::faultAction (hypha::fault::Id id, bool press)
{
    using Id = hypha::fault::Id;
    if (id == Id::none || informationBlockedByBlind()) return {};
    if (id == Id::attach || id == Id::allStop)
    {
        if (press) showOperationsMenu (nullptr);
        return hypha::i18n::tr ("MENU");
    }
    if (id == Id::write) return observatoryView.acceptsMeasureFilePresentation (feedbackStrip.failedSave) ? feedbackStrip.saveAgain (observatoryView, press) : juce::String();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (! isPost) return {};
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL)
    if (id >= Id::appStart && id <= Id::appAudio && referenceAppEntry.isVisible() && referenceAppEntry.request)
    {
        using namespace hypha::app_compare;
        const auto view = referenceAppEntry.presented (processorRef.postAppSnapshot());
        if (appSideOffer (view) == PostAppAction::choose && hypha::fault::appFailure (view, true) == id)
        {
            if (press) referenceAppEntry.request (PostAppAction::choose);
            return "APP";
        }
    }
   #endif
    if ((id == Id::link || (id >= Id::source && id <= Id::library))
        && referenceView.isVisible() && referenceView.onAction && scaleRoot.getWidth() >= 375
        && hypha::reference_ui::offersOpenReference (referenceView.state()))
    {
        if (press) referenceView.onAction();
        return scaleRoot.getWidth() >= 450 ? hypha::i18n::tr ("OPEN REFERENCE") : juce::String ("Kirin OS");
    }
   #endif
    return {};
}
