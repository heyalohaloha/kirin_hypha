// Included once by ProductController.cpp after the shared product controller helpers.
std::uint64_t KirinHyphaProcessorBase::beginLogicAutoPress (std::uint64_t generation)
{
   #if JUCE_MAC && ! defined (KIRIN_HYPHA_U07Q)
    if (role == Role::Post && wrapperType == wrapperType_AudioUnit && stoppedNoticeLogic (productAuHostReport()))
        return hypha::signal_product::admission_diag::beginLogicAutoPress (generation, static_cast<std::uint32_t> (getpid()));
   #endif
    juce::ignoreUnused (generation);
    return 0;
}
void KirinHyphaProcessorBase::recordLogicAutoPress (std::uint64_t press, std::uint64_t generation, const char* observation)
{
   #if JUCE_MAC && ! defined (KIRIN_HYPHA_U07Q)
    if (press && role == Role::Post && wrapperType == wrapperType_AudioUnit && stoppedNoticeLogic (productAuHostReport()))
        hypha::signal_product::admission_diag::appendLogicAutoPress (press, generation, static_cast<std::uint32_t> (getpid()), observation);
   #else
    juce::ignoreUnused (press, generation, observation);
   #endif
}
void KirinHyphaProcessorBase::observeLogicAutoPressStatus (const hypha::signal_product::Status& state, bool known)
{
    trackAutoEnd (state, known && state.available);
    using hypha::signal_product::admission_diag::logicAutoStatusMask;
    const auto seen = logicAutoStatusMask (logicAutoPress, logicAutoGeneration, state, known,
                                           (logicAutoStatusSeen & 8u) != 0, signalMeasureCallback.ownsPostOutput());
    const auto emitOnce = [&] (unsigned bit, const char* observation)
    {
        if (! (seen & bit) || (logicAutoStatusSeen & bit)) return;
        logicAutoStatusSeen |= bit;
        recordLogicAutoPress (logicAutoPress, logicAutoGeneration, observation);
    };
    emitOnce (1, "native_start_observed");
    emitOnce (2, "quiet_witness_observed");
    emitOnce (4, "post_output_fence_observed");
    emitOnce (8, "tail_fence_observed");
    emitOnce (16, "generation_revoked_observed");
    emitOnce (32, "plugin_output_fence_cleared_not_normal_audio_proof");
}
void KirinHyphaProcessorBase::endLogicAutoControl (std::uint64_t generation, bool release, bool accepted)
{
    if (logicAutoPress && generation == logicAutoGeneration)
        recordLogicAutoPress (logicAutoPress, generation, release
            ? (accepted ? "release_command_accepted" : "release_command_rejected")
            : (accepted ? "stop_command_accepted" : "stop_command_rejected"));
}

std::array<std::uint64_t, 3> KirinHyphaProcessorBase::currentAutoResultContext() const noexcept
{
    return { restoreOrPairTicket(), liveCompare.resultFormat.number.load (std::memory_order_acquire), productRevision };
}

bool KirinHyphaProcessorBase::autoResultContextCurrent (bool forView) const noexcept
{
    return hypha::signal_product::autoContextMatches (autoResultStartContext, currentAutoResultContext(),
        liveCompare.authority.restoring(), forView ? autoResultViewRevision : 0);
}

bool KirinHyphaProcessorBase::expireAutoResultContext() noexcept
{
    if (! autoResultStartContext[0] || autoResultContextCurrent (true)) return false;
    autoResultStartContext = {};
    autoResultViewRevision = 0;
    autoPresentationPress = autoPresentationNativeAction = 0;
    autoPresentationStage = 0;
    productSnapshot.automatic = {};
    productSnapshot.upperBounds.clear();
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    const auto scope = currentAutoResultContext();
    if (! productSnapshot.signal.standaloneReceipt || signalFilePair != scope[0]
        || signalFileFormat != scope[1] || signalFileRevision != scope[2] || liveCompare.authority.restoring())
   #endif
        productSnapshot.signal = {};
    productSnapshot.automatic.revision = ++productSnapshotRevision;
    return true;
}

#include "ProductAutoContinuation.h"
bool KirinHyphaProcessorBase::requestProductMeasurement (const hypha::measure_face::ProductRequest& request)
{
    if (! messageThread() || role != Role::Post) return false;
    expireAutoResultContext();
    namespace diag = hypha::signal_product::admission_diag;
    const auto note = [&] (diag::LogicAttempt step) {
       #if JUCE_MAC && ! defined (KIRIN_HYPHA_U07Q)
        // Never attribute an unrecognized AU proxy or other format to Logic.
        if (wrapperType == wrapperType_AudioUnit && stoppedNoticeLogic (productAuHostReport()))
            diag::appendLogicStartRequest (request.automatic, request.generation, static_cast<std::uint32_t> (getpid()), step);
       #else
        juce::ignoreUnused (step);
       #endif
    };
    recordLogicAutoPress (request.logicPress, request.generation, "ui_forwarded");
    const auto refuse = [&] (diag::LogicAttempt step) {
        note (step); recordLogicAutoPress (request.logicPress, request.generation, diag::logicAttemptLabel (step));
        return false;
    };
    if (! request.generation) return refuse (diag::LogicAttempt::noGeneration);
    if (productRequested) return refuse (diag::LogicAttempt::busy);
    if (request.generation != signalUserGeneration()) return refuse (diag::LogicAttempt::staleGeneration);
    if (request.automatic != (measureModePreference() == 0)) return refuse (diag::LogicAttempt::modeMismatch);
    if ((! request.automatic && (! request.signal || ! productPlan || productPlan->passive()
                                || ! sameSelection (*request.signal, *productPlan)))
        || (request.automatic && request.signal)) return refuse (diag::LogicAttempt::planMismatch);
    bool continuingSignalPilot = false;
    std::uint64_t presentationRun = 0;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    hypha::signal_product::Status before {};
    const auto inspected = signalMeasureCallback.inspectCurrent (before);
    const auto exact = inspected && before.generation == request.generation;
    const bool first = request.automatic && exact && before.stage == 1;
    const auto startContext = currentAutoResultContext();
    const auto nativeAction = signalMeasureCallback.currentActionGeneration();
    if (request.automatic)
        presentationRun = hypha::signal_product::autoPresentationRun (exact && before.available, before.stage,
            request.generation, before.generation, nativeAction,
            productSnapshot.automatic.run, autoPresentationPress, autoPresentationStage,
            autoResultContextCurrent());
    // Only an offer that was itself asked to continue: never one prepared a tick earlier.
    const bool continued = first && autoRequested && autoRequested == productSnapshot.automatic.run;
    if (continued) presentationRun = productSnapshot.automatic.run; // the same result and file
    continuingSignalPilot = ! request.automatic && exact && before.available && before.stage == 3;
   #endif
    const auto received = handleSignalUserAction (hypha::signal_measure::NativeCallback::UserAction::start, request.generation);
    note (received ? diag::LogicAttempt::nativeAccepted : diag::LogicAttempt::nativeRejected);
    recordLogicAutoPress (request.logicPress, request.generation,
                          received ? "native_control_accepted" : "native_control_rejected");
    if (! received) return false;
    // A later confirmed button press owns its own receipt; never give it an old trace ID.
    logicAutoPress = request.automatic ? request.logicPress : 0;
    logicAutoGeneration = logicAutoPress ? request.generation : 0;
    logicAutoStatusSeen = 0;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    const bool contextSurvived = hypha::signal_product::autoContextMatches (startContext,
        currentAutoResultContext(), liveCompare.authority.restoring());
    if (! contextSurvived) presentationRun = 0;
    if (request.automatic && first && contextSurvived && presentationRun)
    {
        autoResultStartContext = startContext;
        autoResultViewRevision = 0;
    }
    // Only an actually accepted start updates the display lineage, never a UI prompt.
    autoPresentationPress = presentationRun ? request.generation : 0;
    autoPresentationNativeAction = presentationRun ? (before.stage ? request.generation : nativeAction) : 0;
    autoPresentationStage = presentationRun ? before.stage : 0;
    signalFilePair = restoreOrPairTicket();
    signalFileFormat = liveCompare.resultFormat.number.load (std::memory_order_acquire);
    signalFileRevision = productRevision;
    if (continued) reopenContinuedAuto();
    else if (first)
    {
        autoListPlan = autoPlanPreference();
        autoListShape = autoShapeNow;
        signalMeasureCallback.takeFileStop();
        const auto name = pairName();
        hypha::signal_product::kirin_hypha_auto_begin (measureDisplayOwner, request.generation,
                                                       name.toRawUTF8(), name.getNumBytesAsUTF8());
    }
   #endif
    productRequested = request.generation;
    auto& result = productSnapshot.automatic;
    const bool listKept = ! request.automatic && autoListKept();
    if (listKept) autoListHold.lend (result);
    else autoListHold.clear();
    const bool replay = listKept || (! request.automatic && productPlan && productPlan->origin.valid()
        && productPlan->origin.run == result.run && result.lookup (productPlan->origin));
    const bool sameAuto = request.automatic && presentationRun && presentationRun == result.run;
    if (! replay && ! sameAuto)
    {
        if (! request.automatic || ! presentationRun) { autoResultStartContext = {}; autoResultViewRevision = 0; }
        result = {};
        productSnapshot.upperBounds.clear();
        result.run = request.automatic ? presentationRun : productRequested;
        if (request.automatic && productPlan && productPlan->origin.valid() && ! productSnapshot.signal.plans.empty())
        {
            productPlan = productSnapshot.signal.plans.front();
            productSnapshot.signal.selection = *productPlan;
        }
    }
    // No completed curve describes the new pending measurement.
    productSnapshot.signal.startTake (request.automatic ? 0 : request.generation, continuingSignalPilot);
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    // A withdrawal before the next poll still belongs to this accepted press.
    if (request.automatic)
    {
        autoEndAction = request.generation;
        autoEndStarted = hypha::live_compare::callbackWallNanos();
        if (result.ended) result.forgetEnd();
    }
    else signalTakeAction = productSnapshot.signal.takeAction = request.generation;
   #endif
    productSnapshot.signal.results.clear();
    result.signalOwnedStage = ! request.automatic;
    result.status = productSnapshot.signal.status = "CHECKING";
    result.stage = hypha::measure_face::SessionStage::preparing;
    result.revision = ++productSnapshotRevision;
    return true;
}

bool KirinHyphaProcessorBase::readProductSnapshots (
    hypha::measure_face::AutoSnapshot& automatic, hypha::measure_face::SignalSnapshot& signal)
{
    if (! messageThread() || role != Role::Post) return false;
    expireAutoResultContext();
    settleAutoList(); // the page may have changed since the last service tick
    if (! productSnapshot.copyForView (automatic, signal)) return false;
    if (expireAutoResultContext()) productSnapshot.copyForView (automatic, signal);
    hypha::signal_product::resultLinks (automatic, productSnapshot.upperBounds, exposeStaticSeries);
    hypha::signal_product::scopeResultView (measureModePreference(), autoResultContextCurrent (true), automatic, signal);
    return true;
}
std::optional<hypha::measure_face::current_item::ViewPoll>
KirinHyphaProcessorBase::readCurrentAutoItemForView (std::uint64_t generation)
{
    if (! messageThread() || role != Role::Post || ! generation || currentAutoViewPollSerial == UINT64_MAX)
        return {};
    using namespace hypha::measure_face::current_item;
    hypha::signal_product::CurrentPostItem current {};
    if (! signalMeasureCallback.currentAutoItem (current)) return {};
    const auto& i = current.item;
    const auto& p = current.expected.pair;
    if (i.phase != 1 || ! i.stamp || ! i.list || ! i.ordinal
        || i.family >= static_cast<std::uint8_t> (Item::count)) return {};
    const BodyKey native { i.pair, i.plan, i.nativeRun, i.take, i.preparation, i.clock };
    const BodyKey expected { p.generation, p.plan, p.run, p.take,
                             current.expected.preparation, p.clock };
    if (! expected.known() || i.stamp != p.take || ! (native == expected)) return {};
    const auto family = static_cast<Item> (i.family);
    std::optional<Tone> tone;
    if (family == Item::Gain || family == Item::Static)
        tone = Tone { i.programHz, i.levelCdbfs };
    // Recipe identity comes from the pending ticket bound to this exact current owner,
    // not from any accepted or completed result or UI ordinal.
    return ViewPoll { ++currentAutoViewPollSerial, generation,
                      { expected, i.list, p.take, i.ordinal, Phase::active, VisibleMode::autoMeasure },
                      StatusInput { family, native, i.list, i.stamp, i.ordinal, tone } };
}
#include "ProductAutoEnd.h"
