// Implementation included only by the processor's existing message-thread service.
#if ! KIRIN_HYPHA_PRE_DISPLAY && ! defined (KIRIN_HYPHA_U07Q)
#include "MeasureBackupWorker.h"

std::vector<std::string> KirinHyphaProcessorBase::autoBackupTags() const
{
    return measureBackupWorker ? measureBackupWorker->ownTags() : std::vector<std::string> {};
}

void KirinHyphaProcessorBase::serviceAutoResultBackup()
{
    if (role != Role::Post || ! measureDisplayOwner) return;
    using namespace hypha::measure_backup;
    if (measureBackupWorker)
        if (const auto done = measureBackupWorker->take(); done)
        {
            if (canRecover (done->files)) measureBackupConfirmed = done->token;
            else measureBackupFailed = done->token;
        }

    const auto& view = productSnapshot.automatic;
    using hypha::measure_face::SessionStage;
    const auto terminal = view.stage == SessionStage::complete ? Terminal::completed
                        : view.interruptedRun && view.interruptedRun == view.run ? Terminal::interrupted : Terminal::none;
    const Snapshot settled { view.run, view.fileToken, static_cast<unsigned> (std::max (0, view.measured)), terminal };
    if (view.autoObservedRun != view.run || ! needsSnapshot (settled, measureBackupSubmitted)
        || ! autoResultContextCurrent (true)) return;

    if (! measureBackupWorker) measureBackupWorker = std::make_unique<Worker>();
    if (! measureBackupWorker->readyForWrite()) return;
    hypha::measure_file::FrozenMeasureFile frozen;
    const auto copied = hypha::signal_product::kirin_hypha_measure_auto_copy_for_backup (measureDisplayOwner,
        view.fileToken, view.run, hypha::measure_file::FrozenMeasureFile::captureAuto, &frozen);
    if (! copied) { measureBackupSubmitted = view.fileToken; measureBackupFailed = view.fileToken; return; }
    if (measureBackupWorker->submit (view.fileToken, std::move (frozen)))
        measureBackupSubmitted = view.fileToken;
}
#endif
