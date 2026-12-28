// Included once by ProductLogicAutoPressController.h. Message thread only.
// Whether the stopped list on screen can be continued, and the user's choice.
// Nothing here starts a measurement: the next press does, from -60 dBFS.
#if ! KIRIN_HYPHA_PRE_DISPLAY
extern "C" std::uint32_t kirin_hypha_auto_parked (std::uint64_t run) noexcept;
extern "C" std::uint8_t kirin_hypha_auto_resume (KirinMeasureDisplayOwner*, std::uint64_t run,
                                                std::uint32_t passed, std::uint8_t reopen) noexcept;
#endif

void KirinHyphaProcessorBase::refreshAutoContinuation (bool running, bool held) noexcept
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    using hypha::measure_face::SessionStage;
    auto& r = productSnapshot.automatic;
    // The request's bit must not move under a running trial, nor between two items of a continued one.
    const bool ended = r.interruptedRun == r.run || r.fileToken != 0 || autoListHold.stageOf (r) == SessionStage::complete;
    const bool holding = autoContinued.holds (r.run, running, ended, hypha::live_compare::callbackWallNanos());
    if (! holding && ! running && r.stage != SessionStage::measuring && r.stage != SessionStage::history)
    {
        autoContinuable = 0;
        const auto& plans = productSnapshot.signal.plans;
        if (r.run && r.measured && autoListHold.stageOf (r) != SessionStage::complete && ! plans.empty()
            && autoResultContextCurrent())
        {
            // The same device buffer, rate and DAW as the measured items.
            const auto& now = plans.front(); // a list with no drawn point yet is judged in Rust alone
            const bool same = r.points.empty() || (now.sampleRate == r.points.front().selection.sampleRate
                && now.buffer == r.points.front().selection.buffer && now.host == r.points.front().selection.host);
            const auto passed = same && autoPlanPreference() == autoListPlan && autoShapeNow == autoListShape ? kirin_hypha_auto_parked (r.run) : 0u;
            if (passed && kirin_hypha_auto_resume (measureDisplayOwner, r.run, passed, 0)) autoContinuable = r.run;
        }
    }
    // A held POST keeps the trial alive, so nothing is parked yet. Two items are
    // what Rust needs to continue a list.
    const bool onRelease = held && r.run && r.measured && r.lastOrdinal >= 2 && autoListHold.stageOf (r) != SessionStage::complete
        && autoResultContextCurrent() && autoPlanPreference() == autoListPlan && autoShapeNow == autoListShape;
    if (r.resumeOnRelease != onRelease) { r.resumeOnRelease = onRelease; r.revision = ++productSnapshotRevision; }
    publishAutoContinuation();
   #else
    juce::ignoreUnused (running, held);
   #endif
}

void KirinHyphaProcessorBase::publishAutoContinuation() noexcept
{
    auto& r = productSnapshot.automatic;
    const bool offered = autoContinuable != 0 && autoContinuable == r.run;
    const bool chosen = autoContinues();
    if (r.resumable == offered && r.continuing == chosen) return;
    r.resumable = offered;
    r.continuing = chosen;
    r.revision = ++productSnapshotRevision;
}

void KirinHyphaProcessorBase::setAutoContinuation (bool continueList)
{
    if (! messageThread() || role != Role::Post || ! productSnapshot.automatic.run) return;
    const auto fresh = continueList ? std::uint64_t {} : productSnapshot.automatic.run;
    if (autoFreshRun == fresh) return;
    autoFreshRun = fresh;
    signalMeasureCallback.invalidateForNativeRelease (SignalEnd::planChanged); // the offer on screen was prepared for the other choice
    publishAutoContinuation();
}

// The accepted first press of a continued list: same result, same file, thawed.
void KirinHyphaProcessorBase::reopenContinuedAuto() noexcept
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    auto& r = productSnapshot.automatic;
    signalMeasureCallback.takeFileStop();
    if (kirin_hypha_auto_resume (measureDisplayOwner, r.run, kirin_hypha_auto_parked (r.run), 1))
        r.fileToken = 0;
    r.interruptedRun = 0;
    autoContinued.accepted (r.run, hypha::live_compare::callbackWallNanos());
   #endif
}
