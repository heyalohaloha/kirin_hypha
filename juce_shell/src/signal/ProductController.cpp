#include "ProductAutoRunIdentity.h"
#include "../HyphaDisplayNumber.h"
#include "ProductAutoTerminalReceipt.h"
#include "../measure/MeasureLayout.h"
#include "../PluginProcessor.h"
#include "../HostExecutableIdentity.h"
#include "../measure/MeasureReleaseHint.h"
#include "HostBuffer.h"
#include "ProductAdmissionDiag.h"
#include "AdmissionObservationStages.h" // cubaseGeometryWaitReason in ProductControllerObserve.h (MSVC C3861 without it)
#include "MeasureAdmissionFeedback.h"
#include "ProductBlockMessage.h"
#include "ProductAuClockReason.h"
#include "ProductLevelSeries.h"
#include "ProductFile.h"
#include <set>
#include <cstring>
#include "ProductToneGroup.h"
#include "ProductStereoSeries.h"
#include "ProductMeasurementSeries.h"
#include "ProductReadingKeep.h"
#include "ProductAutoCommit.h"
#include "ProductSpectralSeries.h"
#include "HyphaBuildIdentity.h"
#if JUCE_WINDOWS
 #include <process.h>
#else
 #include <unistd.h>
#endif
#include "ProductIdentityRead.h"
namespace hypha::signal_product::controller_plan
{
hypha::measure_face::SignalSelection offeredPlan (const HostEvidence&, bool level);
bool describe (const hypha::measure_face::SignalSelection&, const HostEvidence&, RunSpec&, const char*& reason);
}
namespace
{
bool messageThread() noexcept
{
    auto* manager = juce::MessageManager::getInstanceWithoutCreating();
    return manager && manager->isThisTheMessageThread();
}
using hypha::signal_product::reason::blockedAuClock;
#if JUCE_MAC && ! defined (KIRIN_HYPHA_U07Q)
bool stoppedNoticeLogic (juce::uint64 hostReport) noexcept
{
    if (! messageThread()) return false;
    static const auto executable = hypha::host_identity::current().name;
    return hypha::signal_product::attributedLogicAu (executable, hostReport);
}
#endif
using Selection = hypha::measure_face::SignalSelection;
bool isNoiseResult (const Selection& p) { return p.recipeCode == 30 || p.family == "THD+N"; }
bool sameSelection (const hypha::measure_face::SignalSelection& a, const hypha::measure_face::SignalSelection& b)
{
    if (! a.usable() || ! b.usable() || a.plan != b.plan || a.focus != b.focus || a.locked != b.locked
        || a.programDigest != b.programDigest || a.recipeCode != b.recipeCode
        || a.edited != b.edited || ! (a.origin == b.origin) || a.calibration != b.calibration
        || a.repeats != b.repeats || a.buffer != b.buffer || a.sampleRate != b.sampleRate
        || a.host != b.host || a.format != b.format || a.family != b.family
        || a.segments.size() != b.segments.size()) return false;
    for (size_t i = 0; i < a.segments.size(); ++i)
    {
        const auto& x = a.segments[i]; const auto& y = b.segments[i];
        if (x.wave != y.wave || x.hz != y.hz || x.endHz != y.endHz || x.peakDbfs != y.peakDbfs
            || x.frames != y.frames || x.seed != y.seed || x.channel != y.channel) return false;
    }
    return true;
}
#include "ProductStaticSeries.h"
#if ! KIRIN_HYPHA_PRE_DISPLAY
 #include "ProductAutoExport.h"
#endif
}
const char* KirinHyphaProcessorBase::signalProductTransientBlock() const noexcept
{
   #if defined (KIRIN_HYPHA_U07Q)
    return nullptr; // qualification owns its own hold/receipt/repair lane
   #else
    using namespace hypha::signal_product;
    if (role != Role::Post) return nullptr;
    HostEvidence host {};
    PassiveObservation::ReadState why {};
    if (signalMeasureCallback.passiveBlocks.read (host, hypha::live_compare::callbackWallNanos(), &why))
        return nullptr;
   #if JUCE_MAC
    if (wrapperType == wrapperType_AudioUnit && why == PassiveObservation::ReadState::noRecentCallback
        && stoppedNoticeLogic (productAuHostReport())) return logicStoppedRouteBlock;
   #endif
    if (why == PassiveObservation::ReadState::playing) return blockedAuClock (why);
    if (messageThread())
    {
        static const auto executable = hypha::host_identity::current().name;
        const unsigned wrapper = wrapperType == wrapperType_AudioUnit ? 1
            : wrapperType == wrapperType_VST3 ? 2 : wrapperType == wrapperType_AAX ? 3 : 0;
        if (const auto* specific = stoppedRouteNotice (why, wrapper, executable)) return specific;
    }
    if (wrapperType == wrapperType_AAX && why == PassiveObservation::ReadState::transport)
        return aaxStoppedTransportBlock;
    if (wrapperType == wrapperType_AAX && why == PassiveObservation::ReadState::noRecentCallback)
        return "BLOCKED AAX NO RECENT PROCESSING";
    if (wrapperType == wrapperType_AAX && why == PassiveObservation::ReadState::recordingOrBypass)
        return "BLOCKED AAX RECORDING OR BYPASS"; // current presentation only; no authority change
    return why == PassiveObservation::ReadState::offlineRender || why == PassiveObservation::ReadState::variableVstQuantum
        || why == PassiveObservation::ReadState::formatTransition
        || (wrapperType == wrapperType_VST3 && reason::vst3StoppedTransportNotice (why)) ? blockedAuClock (why) : nullptr;
   #endif
}
const char* KirinHyphaProcessorBase::signalProductReleaseHint() noexcept
{
    using namespace hypha::measure_face;
   #if ! defined (KIRIN_HYPHA_U07Q)
    using hypha::signal_product::HostEvidence;
    using hypha::signal_product::PassiveObservation;
    if (role == Role::Post)
    {
        if (signalMeasureCallback.stopComesFirst()) return releaseHint (ReleaseObservation::measuring);
        HostEvidence snapshot {};
        PassiveObservation::ReadState why {};
        if (! signalMeasureCallback.passiveBlocks.read (snapshot, hypha::live_compare::callbackWallNanos(), &why))
        {
            if (why == PassiveObservation::ReadState::offlineRender) return releaseHint (ReleaseObservation::offline);
            if (why == PassiveObservation::ReadState::noRecentCallback) return releaseHint (ReleaseObservation::noRecentProcessing);
            if (why == PassiveObservation::ReadState::formatTransition) return releaseHint (ReleaseObservation::formatChanging);
        }
    }
   #endif
    return releaseHint (ReleaseObservation::other);
}
#include "ProductStoppedPlanObservationV2.h"
#include "ProductConfirmedBufferController.h"
#include "ProductControllerObserve.h"
void KirinHyphaProcessorBase::serviceProductSignal()
{
    using namespace hypha::signal_product;
    EndpointIdentity e {};
    RunSpec request {};
    admission_diag::Observation diagnostic (messageThread());
    auto& h = e.host;
    bool readingNoise = false, cubaseGeometryOnly = false;
    const char* reason = "BLOCKED HOST";
   #if JUCE_MAC
    if (wrapperType == wrapperType_AudioUnit)
        diagnostic.auHost (auHostReport.load (std::memory_order_acquire), role == Role::Post,
                           static_cast<std::uint32_t> (getpid()), loggedAuHostReport);
    localMacSignalDiagnostic.beginTick();
   #endif
    const bool valid = observeProductSignal (e, request, readingNoise, cubaseGeometryOnly, reason);
   #if JUCE_MAC
    localMacSignalDiagnostic.endTick();
   #endif
    const auto turn = signalReadGrace.turn (hypha::live_compare::callbackWallNanos(), valid, e.post && complete (e.instance), signalReadBusy, signalNameLent);
    if (turn == ReadGrace::Turn::drop) e = {}; else if (turn == ReadGrace::Turn::wait) return signalMeasureCallback.keepThroughUnreadable();
    if (! valid) signalMeasureCallback.observedHostAt (0);
    signalMeasureCallback.service (valid || (e.post && complete (e.instance)) ? e : EndpointIdentity {}, valid && e.post && e.route != 2 ? &request : nullptr);
    if (role != Role::Post) { diagnostic.pre (signalMeasureCallback, e, request); return; }
    expireAutoResultContext();
    using Stage = hypha::measure_face::SessionStage;
    auto& result = productSnapshot.automatic;
    auto& signal = productSnapshot.signal;
    Status state {};
    const bool statusKnown = signalMeasureCallback.inspectCurrent (state);
    const bool present = statusKnown && state.available;
    const bool knownLogic = valid && h.wrapper == 1 && logicAuName (juce::String::fromUTF8 (h.executable));
    const bool nonQuiet = present && showLogicNonQuietOffer (knownLogic,
        state.witnessTrip == WitnessObservation::heard, state.ready,
        state.started || state.owns || state.tail || state.revoked);
    if (diagnostic.enabled())
        diagnostic.post (signalMeasureCallback, e, request, state, statusKnown, valid, present,
                         cubaseGeometryOnly ? "CUBASE_GEOMETRY_ONLY" : reason,
                         measureModePreference(), productRevision, outputStates() == 0);
    observeLogicAutoPressStatus (state, statusKnown);
    settleAutoList(); refreshAutoContinuation (present && (state.started || state.owns || state.tail), present && state.tail);
    if (! present || state.generation != productRequested) productRequested = 0;
    NativeResult point {};
    if (valid && request.automatic && signalMeasureCallback.takeResult (point))
    {
        if (autoResultContextCurrent() && hypha::signal_product::isCurrentAutoPoint (result.run, point.session)
            && point.plan == request.plan && point.generation == request.pair
            && takeAutoPoint (point, h))
        {
            hypha::signal_product::spectral::attachAdded (result, hypha::signal_product::takeAddedPoints (signalMeasureCallback.fileSerial(), point));
            if (logicAutoGeneration && statusKnown && state.generation == logicAutoGeneration && point.receipt)
                recordLogicAutoPress (logicAutoPress, logicAutoGeneration, "exact_post_result_receipt");
            result.autoObservedRun = result.run;
            signal.status = result.status; result.revision = ++productSnapshotRevision; result.pair = measurePairStamp();
            hypha::signal_product::measured::reportTrends (result, point.kind, exposeStaticSeries);
           #if ! KIRIN_HYPHA_PRE_DISPLAY
            auto file = takeFilePart (signalMeasureCallback.fileSerial());
            const bool accepted = kirin_hypha_auto_accept (measureDisplayOwner, file.release(), point.session,
                point.ordinal, point.run, point.plan, point.generation, point.receipt, point.finished);
            const bool hadToken = result.fileToken != 0;
            if (accepted && point.finished && autoResultContextCurrent()) freezeAutoFile (measureDisplayOwner, result, false);
            if (const auto* note = terminalReceiptNote (logicAutoGeneration && statusKnown
                    && state.generation == logicAutoGeneration && point.receipt, point.finished,
                    accepted, hadToken, result.fileToken != 0))
                recordLogicAutoPress (logicAutoPress, logicAutoGeneration, note);
           #endif
        }
        return;
    }
    if (valid && ! request.automatic && productPlan && signalMeasureCallback.takeResult (point))
    {
        // readResult verifies plan/pair/run. A pilot cannot finish SIGNAL.
        if (point.kind != 0 && point.count != 0)
            signal.takeRequested = false;
       #if ! KIRIN_HYPHA_PRE_DISPLAY
        // One receipt for every kind: Rust hands over a file only for a reading with a value.
        const hypha::signal_product::ReceiptWords words { signal };
        {
            auto file = takeSignalFile (signalMeasureCallback.fileSerial());
            signal.standaloneReceipt = file && point.plan == productPlan->plan && point.count == productPlan->repeats
                && point.generation == request.pair && sameSelection (signal.selection, *productPlan)
                && signalFileRevision == productRevision && signalFilePair == restoreOrPairTicket()
                && signalFileFormat == liveCompare.resultFormat.number.load (std::memory_order_acquire)
                && ! liveCompare.authority.restoring()
                && kirin_hypha_signal_file_accept (measureDisplayOwner, file.release(), point.run, point.plan,
                                                   point.generation, point.receipt, JucePlugin_VersionString)
                ? point.receipt : 0; signal.pair = measurePairStamp(); signal.loudness.reset(); if (point.kind == 3 && signal.standaloneReceipt) signal.loudness = std::array<double, 2> { point.low, point.high };
        }
       #endif
        if (point.kind >= 40 && point.kind <= 43 && point.count == 3 && point.plan == productPlan->plan && point.generation == request.pair)
        {
            result.revision = ++productSnapshotRevision;
            return hypha::signal_product::measured::replayResidual (result, signal, point, *productPlan, sameSelection);
        }
        if ((point.kind == 32 || point.kind == 36) && point.count == 3 && point.plan == productPlan->plan)
        {
            // One replayed axis by itself does not requalify the other three.
            result.stage = Stage::stopped;
            result.status = signal.status = point.kind == 36 ? "PARTIAL NO STEREO FLOOR" : "PARTIAL NEED MATCHED AXIS";
            if (point.gaps & 32u) signal.status = result.status += juce::String::fromUTF8 (u8"  < −144 dBFS");
            result.revision = ++productSnapshotRevision;
            return;
        }
        if ((point.kind == 27 || point.kind == 31) && point.count == 3 && point.plan == productPlan->plan)
            return hypha::signal_product::keepTone (result, signal, point, *productPlan, ++productSnapshotRevision, sameSelection);
        if (point.kind == 15 && point.count == 3 && point.plan == productPlan->plan)
        {
            result.stage = point.qualifier ? Stage::complete : Stage::stopped;
            result.status = signal.status = hypha::signal_product::spectral::order (point);
            if (point.gaps & 32u) signal.status = result.status += juce::String::fromUTF8 (u8"  < −144 dBFS");
            result.revision = ++productSnapshotRevision;
            return;
        }
        if ((point.kind == 13 || point.kind == 14) && point.count == 3 && point.plan == productPlan->plan)
        {
            result.stage = Stage::stopped;
            result.status = signal.status = point.kind == 14 ? juce::String (point.qualifier == 2 ? "DELAY UNSTABLE" : "PARTIAL NO INDEPENDENT FLOOR")
                : juce::String ("PARTIAL NEED PINK");
            if (point.gaps & 32u) signal.status = result.status += juce::String::fromUTF8 (u8"  < −144 dBFS");
            result.revision = ++productSnapshotRevision;
            return;
        }
        auto publishTime = [&] (bool trusted, auto publish)
        {
            signal.results.clear();
            if (trusted && point.receipt && point.generation == request.pair && sameSelection (signal.selection, *productPlan))
            {
                if (const auto* old = result.lookup (productPlan->origin);
                    old && old->trial != point.receipt && sameSelection (old->selection, *productPlan))
                {
                    auto observed = *old;
                    observed.trial = point.receipt; observed.varying = false;
                    observed.low = point.low; observed.high = point.high; observed.delta = point.value;
                    observed.spectrum.assign (point.curve.begin(), point.curve.end());
                    hypha::signal_product::measured::timeEvidence (observed, point);
                    publish (result, signal, observed);
                }
            }
        };
        if ((point.kind == 11 || point.kind == 12) && point.count == 3 && point.plan == productPlan->plan)
        {
            result.stage = point.kind == 12 ? Stage::stopped : Stage::complete;
            result.status = signal.status = point.kind == 12 ? juce::String ("PARTIAL NO RESOLVED TRANSITION") : dynamicsLabel (point);
            result.revision = ++productSnapshotRevision;
            publishTime (point.kind == 11 && ! point.qualifier && productPlan->recipeCode == 21,
                         hypha::signal_product::measured::envelopeSeries);
            return;
        }
        if (point.kind == 49 && point.count == 3 && point.plan == productPlan->plan)
        {
            result.stage = Stage::complete;
            result.status = signal.status = "NO GAIN CHANGE  "
                + hypha::display_number::fixedAscii (std::abs (point.value) < 0.005 ? 0.0 : point.value, 2) + " dB";
            result.revision = ++productSnapshotRevision;
            publishTime (false, hypha::signal_product::measured::envelopeSeries);
            return;
        }
        if ((point.kind == 9 || point.kind == 10) && point.count == 3 && point.plan == productPlan->plan)
        {
            result.stage = point.kind == 10 ? Stage::stopped : Stage::complete;
            const bool burst = productPlan->recipeCode == 26;
            juce::String info = burst ? "PARTIAL NO STABLE BURST"
                : point.qualifier == 2 ? "PARTIAL FINAL NEAR ZERO" : "PARTIAL NO STABLE STEP";
            if (point.kind == 9)
            {
                info = juce::String (burst ? "BURST " : "STEP ") + hypha::display_number::fixedAscii (point.value, 3) + " %";
                if (point.qualifier == 1) info << " / " << hypha::display_number::fixedAscii (point.levels[0][1], 3) << " ms";
                else info << " UNSETTLED";
            }
            result.status = signal.status = info;
            result.revision = ++productSnapshotRevision;
            publishTime (point.kind == 9 && (burst || productPlan->recipeCode == 19)
                         && point.high - point.low <= 0.100000000001, hypha::signal_product::measured::timeSeries);
            return;
        }
        if (point.kind == 8 && point.count == 3 && point.plan == productPlan->plan && point.qualifier <= 1
            && std::isfinite (point.low) && std::isfinite (point.high) && point.low <= point.high)
        {
            result.stage = Stage::stopped;
            result.status = signal.status = point.qualifier
                ? "PARTIAL UNSETTLED " + hypha::display_number::fixedAscii (point.low, 2) + " ... " + hypha::display_number::fixedAscii (point.high, 2) + " dBFS RMS"
                : juce::String ("PARTIAL NO QUIET REFERENCE");
            result.revision = ++productSnapshotRevision;
            return;
        }
        // A level point with a reason has a range (5) or nothing (8), never one number.
        const bool level = point.kind == 1 || point.kind == 2;
        const unsigned reason = level && (point.levels[2][4] == 1. || point.levels[2][4] == 5. || point.levels[2][4] == 7. || point.levels[2][4] == 8. || point.levels[2][4] == 9.)
            ? static_cast<unsigned> (point.levels[2][4]) : 0u;
        const bool varying = point.kind == 2 || (point.kind == 4 && point.qualifier != 0)
            || ((point.kind == 5 || point.kind == 6) && point.high - point.low > 0.100000000001);
        if (point.kind && point.kind <= 7 && std::isfinite (point.value)
            && (!level || validLevelState(point.levels[2][4],point.low,point.high))
            && point.count == productPlan->repeats && point.plan == productPlan->plan)
        {
            auto observed = *productPlan;
            observed.origin = { point.run, point.receipt };
            observed.locked = true;
            result.stage = Stage::complete;
            if (! autoListHold.holds (result) && (! productPlan->origin.valid() || ! result.lookup (productPlan->origin)))
            {
                result.fileToken = 0;
                result.run = point.run;
                result.points = { { observed, point.value, point.low, point.high, true, reason != 7u && reason != 8u, false, varying } };
                result.points.front().reason = reason;
                result.measured = result.decided = 1;
            }
            result.status = signal.status = varying
                ? hypha::display_number::fixedAscii (point.low, 2) + " ... " + hypha::display_number::fixedAscii (point.high, 2)
                    + (point.kind == 4 ? " samples" : point.kind == 5 ? " LU" : " dB")
                : point.kind == 4 ? hypha::signal_product::delayText (point.value, point.levels[0][1] == 1.) : hypha::display_number::fixedAscii (point.value, 2) + ((point.kind == 3 || point.kind == 5) ? " LU" : " dB");
            if (reason)
                result.status = signal.status = juce::String (levelReason (reason))
                    + ((reason == 1u || reason == 5u || reason == 9u)
                           ? "  " + hypha::display_number::fixedAscii (point.low, 2) + " ... " + hypha::display_number::fixedAscii (point.high, 2) + " dB"
                           : juce::String());
            else if (level && productPlan->family == "LEVEL x FREQ")
                result.status = signal.status = result.status + " / " + distortionLabel (point);
            if (point.kind == 4 && point.qualifier >= 4) { result.status = signal.status = point.qualifier == 5 ? "DELAY UNSTABLE RETRY" : "DELAY UNREAD RETRY"; if (! autoListHold.holds (result)) result.points.clear(); }
            if (point.kind == 4 && point.qualifier == 2)
                result.status = signal.status = "NO SINGLE DELAY  " + result.status;
            if (point.kind == 4 && point.qualifier == 3) result.status = signal.status = "DELAY BY FREQUENCY  " + result.status;
            if (point.kind == 7)
            {
                result.status = signal.status = juce::String ((point.qualifier & 1u) ? "PINK LOW COHERENCE  " : "")
                    + juce::String::fromUTF8 (u8"min γ² ") + hypha::display_number::fixedAscii (point.value, 4)
                    + ((point.qualifier & 3u) == 2u ? "  PARTIAL" : "");
                publishTime (productPlan->recipeCode == 13, hypha::signal_product::spectral::pinkSeries);
            }
            if ((point.kind == 5 || point.kind == 6) && validLevelQualifier (point.qualifier, point.kind == 6) && productPlan->origin.valid())
            {
                auto* previous = result.lookup (productPlan->origin);
                if (previous && sameSelection (previous->selection, *productPlan))
                {
                    auto recent = *previous;
                    recent.trial = point.receipt; recent.levels = point.levels; recent.levelFocus = point.qualifier & 3u;
                    recent.postClipWarning = (point.qualifier & 4u) != 0;
                    recent.low = point.low; recent.high = point.high; recent.delta = point.value;
                    recent.varying = point.high - point.low > 0.100000000001;
                    signal.results.clear();
                    if (! appendLevelSeries (signal, recent, productSnapshotRevision + 1)) signal.results.clear();
                }
            }
            if (! varying && ! productPlan->edited && productPlan->locked && productPlan->origin.valid())
                if (const auto* old = result.lookup (productPlan->origin);
                    old && ! old->varying && sameSelection (old->selection, *productPlan)
                    && (point.kind == 1 || point.kind == 6) && std::abs (point.value - old->delta) + 1.e-12 >= 0.05)
                    result.status = signal.status = "CHANGED " + hypha::display_number::fixedAscii (old->delta, 2) + " / " + signal.status;
            signal.receiptWords = signal.status; result.revision = ++productSnapshotRevision;
            return;
        }
    }
    const bool shownSignalTerminal = signal.takeGeneration && ! signal.takeRequested && ! signal.takeInterrupted
        && (result.stage == Stage::complete
            || (result.stage == Stage::stopped && result.status.startsWith ("PARTIAL ")))
        && signal.status == result.status && result.status.isNotEmpty();
    const bool settlingSignal = present && (state.started || state.owns || state.tail || state.revoked);
    if (! valid && displayCompletedSignalWhilePlayback (
            measureModePreference(), shownSignalTerminal, settlingSignal, reason ? reason : "")) return;
    const bool away = signalMeasureCallback.mutedWithoutProcessing(); // said before any mute label
    const char* nextBlock = present && state.otherMeasurement ? "BLOCKED OTHER MEASUREMENT" : nonQuiet ? logicNonQuietBlock : mutesLeftBlock (state, present, valid, diagnostic.firstRejection()); // the next press, not the accepted result
    if (result.stage == Stage::complete && result.run && result.measured)
    {
        const auto note = hypha::measure_face::MeasureLayout::nextRequestStatus (
            result.status, present && state.tail && ! away, valid && ! nextBlock && ! away,
            away ? hypha::measure_face::MeasureLayout::dawProcessingStopped : nextBlock ? nextBlock : reason);
        if (signal.status != note) { signal.status = note; result.revision = ++productSnapshotRevision; }
        return;
    }
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    // Neither a brief handoff with no lease nor a failed read alone ends AUTO or seals a partial file.
    const bool explicitStop = signalMeasureCallback.takeFileStop();
    const auto activeMode = measureModePreference();
    const auto pathWasInterrupted = ! valid
        && (std::strcmp (reason, "BLOCKED PLAYING") == 0 || std::strcmp (reason, "BLOCKED AU LOGIC PLAYING") == 0
            || std::strcmp (reason, "BLOCKED OFFLINE RENDER") == 0
            || std::strcmp (reason, "BLOCKED NATIVE FORMAT CHANGED") == 0
            || std::strcmp (reason, "BLOCKED AU RECORDING OR BYPASS") == 0);
    const auto replacement = present && ! state.started && state.stage == 1 ? state.generation : 0;
    const auto revoked = statusKnown && state.revoked
        ? autoRevokedPresentationRun (state.generation, result.run, autoPresentationPress, autoPresentationNativeAction,
              autoResultContextCurrent()) : 0;
    const auto autoInterrupted = concludeAutoStop (result.knowsAutoInterruption (explicitStop, revoked,
        pathWasInterrupted, replacement), explicitStop, activeMode == 0);
    if (autoInterrupted && result.interruptedRun != result.run)
    {
        result.interruptedRun = result.run;
        result.revision = ++productSnapshotRevision;
    }
    // Only an interrupted SIGNAL press can mark a take from an earlier AUTO.
    if (activeMode == 2 && signal.observeTakeInterruption (revoked))
        result.revision = ++productSnapshotRevision;
    // A SIGNAL continuation or missing status does not seal an AUTO file.
    if (result.measured && ! result.fileToken && autoInterrupted && autoResultContextCurrent())
    {
        freezeAutoFile (measureDisplayOwner, result, true);
        if (result.fileToken) result.revision = ++productSnapshotRevision;
    }
   #endif
    if (valid && (result.stage == Stage::complete || (result.stage == Stage::stopped && result.status.startsWith ("PARTIAL ")))
        && (! present || (! state.started && ! state.revoked)))
    {
        const auto note = present && state.otherMeasurement ? juce::String (nextBlock) : result.status;
        if ((state.otherMeasurement || signal.status == "BLOCKED OTHER MEASUREMENT") && signal.status != note)
        { signal.status = note; result.revision = ++productSnapshotRevision; }
        return;
    }
    if (readingNoise && ! present && result.stage == Stage::complete && result.lookup (productPlan->origin)) return;
    Stage stage = Stage::idle;
    juce::String label;
    const auto pairStop = hypha::measure_face::MeasureLayout::stopCodeForPair (! valid && std::strcmp (reason, "BLOCKED PAIR") == 0); if (away) { label = hypha::measure_face::MeasureLayout::dawProcessingStopped; stage = Stage::stopped; }
    else if (present)
    {
        if (state.tail)          { label = "TAIL ACTIVE"; stage = Stage::stopped; }
        else if (state.revoked)  {
            // Never hide a live witness trip or residual signal behind a setup hint.
            const bool unsafe = state.witnessTrip == WitnessObservation::heard || state.witnessTrip == WitnessObservation::invalid;
            label = unsafe ? "STOP" : nextBlock && ! state.otherMeasurement ? juce::String (nextBlock) : (! valid && ! result.measured && reason ? juce::String (reason) : pairStop);
            stage = Stage::stopped;
        }
        else if (state.owns)     { label = "POST MUTE";   stage = Stage::measuring; }
        else if (state.started)  { label = "CHECKING";    stage = Stage::preparing; }
        else if (nextBlock)      label = nextBlock;
        else if (! valid && std::strcmp (reason, logicStoppedRouteBlock) == 0
                 && state.witnessTrip != WitnessObservation::heard && state.witnessTrip != WitnessObservation::invalid)
                                 { label = reason; }
        else if (state.ready)    { label = "PRESS"; }
        else                     { label = "STANDBY"; }
        const bool hasSpecificNextBlock = label.startsWith ("BLOCKED ");
        if (! hasSpecificNextBlock && state.witnessTrip == WitnessObservation::heard) label << " / LEAK";
        if (! hasSpecificNextBlock && state.witnessTrip == WitnessObservation::invalid) label << " / STATE UNKNOWN";
        if (state.stage && ! hasSpecificNextBlock && label != "BLOCKED STOPPED PAIR")
            label << " " << static_cast<int> (state.stage) << juce::String::fromUTF8 (" · ")
                  << juce::String (state.level / 100.0, state.level % 100 ? 2 : 0) << " dBFS";
    }
    else if (result.run)
    {
        stage = Stage::stopped;
        if (nextBlock) label = nextBlock;
        else if (measureModePreference() == 2 && signal.takeRequested && ! signal.takeInterrupted)
            label = valid ? "BLOCKED PENDING" : reason;
        else
            label = ! valid && ! result.measured && reason ? juce::String (reason) : pairStop;
    }
    const auto mode = measureModePreference();
    if (stage == Stage::idle && (mode == 0 || mode == 2) && (! valid || e.route != 2))
    {
        if (! valid) label = reason;
        else if (const auto held = outputStates()) label = hypha::output_owner::outputBlockCode (held);
        else if (! present) label = nativePreparationBlock (diagnostic.firstRejection(),
            knownLogic, h.wrapper, h.executable);
       #if JUCE_WINDOWS
        if (! present && outputStates() == 0)
            if (const auto* copy = windowsStoppedSignalAlternative (true, mode, productWrapperCode(),
                    productHost.name, label.toRawUTF8(), diagnostic.firstRejection())) label = copy;
       #endif
    }
    if (result.stage == stage && result.status == label && signal.status == label) return;
    result.status = signal.status = label;
    result.stage = stage;
    result.revision = ++productSnapshotRevision;
}
#include "ProductPreparationFeedback.h"
#include "ProductPlanChange.h"
#include "ProductLogicAutoPressController.h"
