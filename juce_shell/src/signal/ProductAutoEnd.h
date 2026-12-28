// Included once by ProductController.cpp. Message thread only.
// Keeps the first reason the latest AUTO press stopped, for the screen and the
// saved file. Reads only; nothing here starts, stops or releases anything.
#if ! KIRIN_HYPHA_PRE_DISPLAY
extern "C" std::uint8_t kirin_hypha_auto_end (KirinMeasureDisplayOwner*, std::uint64_t run, const char* code,
                                             std::uint32_t item, std::uint32_t seconds,
                                             std::uint32_t widestCallbackMs) noexcept;
#endif

void KirinHyphaProcessorBase::trackAutoEnd (const hypha::signal_product::Status& state, bool present) noexcept
{
    if (measureModePreference() == 2u) return trackSignalEnd (state, present);
    auto& r = productSnapshot.automatic;
    if (measureModePreference() != 0u) return;
    // The third pilot owns a new action even before its user press.
    // A withdrawal here must reach the same end display as an active take.
    if (present && (state.started || state.stage == 3))
        if (const auto action = signalMeasureCallback.currentUserActionId(); action && action != autoEndAction)
        {
            autoEndAction = action;
            autoEndStarted = hypha::live_compare::callbackWallNanos();
            if (r.ended) { r.forgetEnd(); r.revision = ++productSnapshotRevision; }
        }
    if (! autoEndAction) return;
    const auto cause = hypha::signal_product::wait_cause::endBook.find (autoEndAction);
    if (cause != hypha::signal_product::wait_cause::Cause::none) noteAutoEnd (static_cast<std::uint8_t> (cause));
}

// SIGNAL says why an unfinished take stopped, until the next press. The user's own Stop needs no reason.
void KirinHyphaProcessorBase::trackSignalEnd (const hypha::signal_product::Status& state, bool present) noexcept
{
    using namespace hypha::signal_product::wait_cause;
    auto& s = productSnapshot.signal;
    // The third pilot owns a new action even before its user press.
    // A withdrawal here must reach the same end display as an active take.
    if (s.takeRequested && present && ! state.otherMeasurement && (state.started || state.stage == 3))
        if (const auto action = signalMeasureCallback.currentUserActionId(); action && action == state.generation
            && (action != signalTakeAction || ! s.takeAction))
            signalTakeAction = s.takeAction = action;
    if (! s.takeAction || s.endCause || ! (s.takeRequested || s.takeInterrupted)) return;
    const auto cause = endBook.find (s.takeAction);
    if (cause == Cause::none || cause == Cause::userStop) return;
    s.endCause = static_cast<std::uint8_t> (cause);
    s.endChannels = endBook.channels (s.takeAction);
    productSnapshot.automatic.revision = ++productSnapshotRevision;
}

// AUTO names its own end; SIGNAL keeps this one of its own. Null if places are left.
const char* KirinHyphaProcessorBase::mutesLeftBlock (const hypha::signal_product::Status& state, bool present,
                                                    bool valid, const char* refused) noexcept
{
    using namespace hypha::signal_product;
    const bool alive = present && ! state.revoked;
    if (alive && state.started) signalEndAction = measureModePreference() == 2u ? signalMeasureCallback.currentUserActionId() : 0;
    else if (alive && state.ready) signalEndAction = 0; // the next pair has its place
    if (! valid || alive) return nullptr;
    const bool ended = signalEndAction && wait_cause::endBook.find (signalEndAction) == wait_cause::Cause::tooManyMuted;
    return mutesLeft (refused ? refused : "", ended) ? "BLOCKED MUTES LEFT" : nullptr;
}

void KirinHyphaProcessorBase::noteAutoEnd (std::uint8_t cause) noexcept
{
    auto& r = productSnapshot.automatic;
    if (! autoEndAction || r.ended) return;
    const auto now = hypha::live_compare::callbackWallNanos();
    autoEndSeconds = autoEndStarted && now > autoEndStarted
        ? static_cast<std::uint32_t> ((now - autoEndStarted) / 1000000000ULL) : 0u;
    autoEndLateMs = hypha::signal_product::wait_cause::endBook.lateMs (autoEndAction);
    r.noteEnd (cause, hypha::signal_product::wait_cause::endBook.channels (autoEndAction));
    r.revision = ++productSnapshotRevision;
}

// A refused item leaves the list exactly as it was. The one that would have ended
// the list ends it by name instead, so what was measured can still be saved.
bool KirinHyphaProcessorBase::takeAutoPoint (const hypha::signal_product::NativeResult& point,
                                             const hypha::signal_product::HostEvidence& host)
{
    using hypha::signal_product::wait_cause::Cause;
    if (hypha::signal_product::commitAuto (productSnapshot.automatic, point, host, productSnapshot.upperBounds)) return true;
    if (point.finished) noteAutoEnd (static_cast<std::uint8_t> (Cause::measurementRejected));
    return false;
}

// Whether the AUTO list on screen stopped part-way.
bool KirinHyphaProcessorBase::concludeAutoStop (bool seen, bool byUser, bool automatic) noexcept
{
    using hypha::signal_product::wait_cause::Cause;
    const auto& r = productSnapshot.automatic;
    seen = seen && automatic;
    // A stop nobody can name is still said, as unknown.
    if (seen) noteAutoEnd (static_cast<std::uint8_t> (byUser ? Cause::userStop : Cause::none));
    const bool partial = seen || (automatic && r.ended && r.run && r.measured > 0 && r.autoObservedRun == r.run
                                  && r.stage != hypha::measure_face::SessionStage::complete);
    if (partial && r.autoObservedRun == r.run) recordAutoEnd(); // before the file is sealed
    return partial;
}

void KirinHyphaProcessorBase::recordAutoEnd() noexcept
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    using hypha::signal_product::wait_cause::Cause;
    const auto& r = productSnapshot.automatic;
    if (! r.ended || ! r.run || ! r.measured || r.stage == hypha::measure_face::SessionStage::complete) return;
    const auto cause = static_cast<Cause> (r.endCause);
    kirin_hypha_auto_end (measureDisplayOwner, r.run,
        cause == Cause::none ? "unknown" : hypha::signal_product::wait_cause::word (cause),
        static_cast<std::uint32_t> (r.lastOrdinal + 1), autoEndSeconds, autoEndLateMs);
   #endif
}
