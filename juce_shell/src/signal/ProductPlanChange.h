// Included once by ProductController.cpp. Message thread only.
// An AUTO list stays until another AUTO starts, or its pair or format ends.
// Changing the SIGNAL plan, or measuring one, never discards it.
bool KirinHyphaProcessorBase::autoListKept() const noexcept
{
    const auto& list = productSnapshot.automatic;
    return list.run != 0 && list.measured > 0 && autoResultContextCurrent (true);
}

static bool planInAutoList (const hypha::measure_face::AutoSnapshot& list, const Selection& plan)
{
    const auto* origin = list.lookup (plan.origin);
    return origin != nullptr && sameSelection (origin->selection, plan);
}

void KirinHyphaProcessorBase::settleAutoList()
{
    auto& list = productSnapshot.automatic;
    const auto mode = measureModePreference();
    if (mode == 0u)
    {
        if (! autoListHold.giveBack (list)) return;
    }
    else if (mode == 2u && productPlan && ! autoListHold.holds (list) && autoListKept()
             && ! planInAutoList (list, *productPlan)) autoListHold.lend (list);
    else return;
    list.revision = ++productSnapshotRevision;
}

// The user left an unfinished AUTO for another plan. Its file is closed now:
// the new plan gives the endpoint another revision, and the parts would not fit it.
void KirinHyphaProcessorBase::sealUnfinishedAuto()
{
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    using Stage = hypha::measure_face::SessionStage;
    auto& list = productSnapshot.automatic;
    if (list.fileToken || ! list.measured || list.autoObservedRun != list.run
        || autoListHold.stageOf (list) == Stage::complete || ! autoResultContextCurrent()) return;
    list.interruptedRun = list.run;
    const auto cause = hypha::signal_product::wait_cause::endBook.find (autoEndAction); // leaving the page comes first
    noteAutoEnd (static_cast<std::uint8_t> (cause == SignalEnd::none ? SignalEnd::planChanged : cause));
    recordAutoEnd();
    freezeAutoFile (measureDisplayOwner, list, true);
   #endif
}

void KirinHyphaProcessorBase::prepareProductPlan (const hypha::measure_face::SignalSelection& asked)
{
    if (! messageThread() || role != Role::Post || productRevision == UINT64_MAX) return;
    expireAutoResultContext();
    auto& list = productSnapshot.automatic;
    const auto* origin = list.lookup (asked.origin);
    const bool noise = isNoiseResult (asked) || (origin && isNoiseResult (origin->selection));
    if (noise && (! origin || autoListHold.stageOf (list) != hypha::measure_face::SessionStage::complete
                  || ! sameSelection (origin->selection, asked)))
    {
        if (productSnapshot.signal.results.empty()) return;
        productSnapshot.signal.results.clear();
        list.revision = ++productSnapshotRevision;
        return;
    }
    if (! asked.usable() || (productPlan && sameSelection (asked, *productPlan) && (! noise || ! productSnapshot.signal.results.empty()))) return;
    signalMeasureCallback.invalidateForNativeRelease (SignalEnd::planChanged);
    auto plan = asked;
    if (autoListKept())
    {
        sealUnfinishedAuto();
        if (planInAutoList (list, plan)) autoListHold.giveBack (list);
        else autoListHold.lend (list);
        autoResultViewRevision = productRevision + 1;
    }
    else { list = {}; autoListHold.clear(); autoResultStartContext = {}; autoResultViewRevision = 0; }
    hypha::signal_product::dropMissingOrigin (list, plan);
    productPlan = plan;
    productSnapshot.signal.selection = plan;
    productSnapshot.signal.startTake (0, false);
    productSnapshot.signal.status.clear(); // new plan, not the previous finished take
    productSnapshot.signal.viewingPlan = ! noise;
    ++productRevision;
    list.revision = ++productSnapshotRevision;
    exposeStaticSeries (list, productSnapshot.signal);
    requestServiceTimer();
}
