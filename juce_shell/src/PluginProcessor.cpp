#include "SurroundProductAdmission.h"
#include "PluginProcessor.h"
#if ! KIRIN_HYPHA_PRE_DISPLAY && ! defined (KIRIN_HYPHA_U07Q)
 #include "MeasureBackupWorker.h"
#endif
#include "PluginEditor.h"
#include "HyphaPluginFormat.h"
#include "ChannelRoles.h"
#include <algorithm>
#if defined (KIRIN_HYPHA_PRODUCT_SIGNAL_BOUNDARY)
extern "C" void kirin_hypha_product_signal_boundary_v1();
#endif
#include <cmath> // B-107: std::abs(float) for the silence peak threshold
namespace
{
    // The ABI sizes are asserted once, in HyphaObservationEquality.h, which HyphaObservatoryFrame.cpp
    // compiles into this same target. A duplicate here went stale at 872/1112 when B-910 grew it.
    // This file does compile on Linux; the target stops earlier on an unrelated GCC ambiguity in
    // AppearanceContract.cpp, so check this object alone with ninja rather than the whole target.
#if KIRIN_HYPHA_GUIDE_TRANSPORT
    static_assert (static_cast<std::uint8_t> (hypha::pre_display::ClockSource::unknown)
                       == KIRIN_HYPHA_CLOCK_UNKNOWN);
    static_assert (static_cast<std::uint8_t> (hypha::pre_display::ClockSource::projectTimeline)
                       == KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE);
    static_assert (static_cast<std::uint8_t> (hypha::pre_display::ClockSource::audioRenderTimeline)
                       == KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE);
#endif
    // C ABI signal-state codes: 0 = Inactive, 1 = Active, 2 = Bypassed.
    uint8_t resolveSignalStateCode (bool bypassed,
                                    bool playing,
                                    bool silent,
                                    bool recording,
                                    bool nonRealtime)
    {
        if (bypassed)
            return 2;
        // B-205: silence gates the displayed Active state even during Record. A held Record
        // session with the transport stopped (playing=false, silent=true) reports Inactive
        // instead of showing stale near-zero residue as a bogus ~-400 LUFS/TP. Record capture is
        // deliberately decided by shouldCaptureBufferForMeasurement() below, so silent
        // non-realtime Record buffers can still advance the Record timeline without forcing the
        // display state to Active.
        // B-230: Studio One can render bounce audio with playing=false before the PRE side has
        // observed the POST Record signal. Non-realtime non-silent buffers are real audio and
        // must feed the meter/Record path, otherwise PRE can close with frames=0 while POST has data.
        if (! silent && (recording || playing || nonRealtime))
            return 1;
        return 0;
    }
    bool shouldCaptureBufferForMeasurement (uint8_t stateCode,
                                            bool bypassed,
                                            bool recording,
                                            bool playing,
                                            bool positionChanged,
                                            bool nonRealtime)
    {
        return ! bypassed
            && (stateCode == 1 || (recording && (playing || positionChanged || nonRealtime)));
    }
}
namespace
{
    class CanonicalBypassParameter final : public juce::AudioParameterBool
    {
    public:
        using juce::AudioParameterBool::AudioParameterBool;
    private:
        // Retain JUCE's setter, notification, threshold and storage. If a host
        // sends 0.49 or 0.5, report the same discrete state heard by processBlock.
        float getValue() const override { return get() ? 1.0f : 0.0f; }
    };
}

KirinHyphaProcessorBase::KirinHyphaProcessorBase (Role roleIn)
    : juce::AudioProcessor (BusesProperties()
          .withInput  ("Input",  juce::AudioChannelSet::mono(), true)
          .withOutput ("Output", juce::AudioChannelSet::mono(), true)),
      role (roleIn), runtimePairProcessId (hypha::live_compare::w5ProcessId()),
      localBlindProductSession ([this] (std::uint64_t epoch) { return releaseLocalBlindProductScope (epoch); }),
      localBlindCapture (localBlindCaptureSide (roleIn), localBlindCaptureHooks (*this))
{
   #if defined (KIRIN_HYPHA_PRODUCT_SIGNAL_BOUNDARY)
    kirin_hypha_product_signal_boundary_v1();
   #endif
    // Host bypass keeps audio unchanged while reporting the matching signal state.
    addParameter (bypassParam = new CanonicalBypassParameter ({ "bypass", 1 }, "Bypass", false));
    // Defer even on the message thread: construction must not synchronously start service.
    // PRE can request Reference before any POST editor exists.
    if (role == Role::Post) triggerAsyncUpdate();
}

#if ! defined (KIRIN_HYPHA_U07Q)
template <typename Sample>
bool KirinHyphaProcessorBase::fenceDirectHostBypass (juce::AudioBuffer<Sample>& buffer) noexcept
{
    // This entry is also distinct from the automatable Bypass parameter.
    // Observing it must revoke the previous measurement even if that parameter
    // stays off. Do not manufacture a render clock or ordinary input samples.
    hypha::signal_product::NativeBlockFacts observed {};
    observed.tick = hypha::live_compare::callbackWallNanos();
    observed.wrapper = wrapperType == wrapperType_AudioUnit ? 1
        : wrapperType == wrapperType_VST3 ? 2 : wrapperType == wrapperType_AAX ? 3 : 0;
    observed.bypass = 1;
    signalMeasureCallback.passiveBlocks.observeNativeBlock (observed);
    // Direct wrapper bypass skips processBlock, including its output witnesses
    // and display taps. Do not present the last measured or auditioned block.
    // No transport read was made here. A bypass is also not an explicit stop.
    if (role == Role::Post) kirin_hypha_note_post_transport (hyphaHandle, false, false);
    lastHostTransport.store (HostTransportReport::absent, std::memory_order_release);
    liveInputPresent.store (false, std::memory_order_relaxed);
    lastMeasurementTimelineActive.store (false, std::memory_order_release);
    liveCompare.hostResetGeneration.fetch_add (1, std::memory_order_release);
    retireHostTiming();
    hostClockContinuity.reset(); // direct host bypass skips the ordinary clock read
    // No callback position can be carried over to a new capture or guide.
    hostClockProbe.publish ({}, 0.0, 0, 0);
    // Direct bypass skips processComparisonPaths. Fence both the pending
    // capture and the published trial without borrowing any output PCM.
    hypha::local_blind::CaptureClockObservation excluded {};
    excluded.bypassed = true;
    localBlindCapture.process (nullptr, 0, excluded, 0);
    if (role == Role::Post && localBlindProductSession.hasPublishedRealtime())
    {
        hypha::local_blind::TrialBlock block {};
        block.bypassed = true;
        localBlindProductSession.render (nullptr, 0, 0, block);
    }
   #if KIRIN_HYPHA_GUIDE_TRANSPORT
    preDisplayClock.publish (0, 0.0, 0, false, hypha::pre_display::ClockSource::unknown);
   #endif
    if (role == Role::Post)
    {
        // The control thread may prepare the renderer while the ring is retired.
        liveCompare.ring.withRealtime ([this] (auto&) noexcept {
            liveCompare.renderer.bypassTransition();
            liveCompare.renderer.revokeTiming();
        });
        liveCompare.preAudible.store (false, std::memory_order_release);
        liveCompare.preWaiting.store (false, std::memory_order_release);
    }
    kirin_hypha_set_signal_state (hyphaHandle, KIRIN_SIGNAL_STATE_BYPASSED);
    if (hyphaHandle != nullptr)
        feedNoMeasurement (static_cast<std::uint32_t> (buffer.getNumChannels()));
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (role == Role::Post && referenceAuditionController)
    {
        referenceAuditionController->noteBypassedBlock();
        if (isNonRealtime()) referenceAuditionController->noteOfflineRender();
    }
   #endif
   #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    noteHostBlockWithoutPostAppOutput();
   #endif
    // As in processSignalNative, revoke the run without clearing a bounce.
    if (isNonRealtime())
    {
        signalMeasureCallback.invalidateForNativeRelease (SignalEnd::offlineRender);
        return false;
    }
    // Existing safety fence mutes only while POST still owns a measurement.
    // With no owner the normal wrapper's bypass PCM is unmodified.
    // Only the newly reachable release/fade arithmetic needs the denormal guard here.
    juce::ScopedNoDenormals releaseNoDenormals;
    return processSignalReleaseOnly (buffer, SignalEnd::passiveRecordOrBypass, false);
}
#endif

void KirinHyphaProcessorBase::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
   #if defined (KIRIN_HYPHA_U07Q)
    qualification.noteHostFlags (hypha::u07q::Run::observedBypass);
   #endif
    if (role == Role::Post) stoppedPeakHostNanos.store (0, std::memory_order_release);
   #if ! defined (KIRIN_HYPHA_U07Q)
    if (fenceDirectHostBypass (buffer)) return;
   #endif
    juce::AudioProcessor::processBlockBypassed (buffer, midi);
}
void KirinHyphaProcessorBase::processBlockBypassed (juce::AudioBuffer<double>& buffer, juce::MidiBuffer& midi)
{
   #if defined (KIRIN_HYPHA_U07Q)
    qualification.noteHostFlags (hypha::u07q::Run::observedBypass);
   #endif
    if (role == Role::Post) stoppedPeakHostNanos.store (0, std::memory_order_release);
   #if ! defined (KIRIN_HYPHA_U07Q)
    if (fenceDirectHostBypass (buffer)) return;
   #endif
    juce::AudioProcessor::processBlockBypassed (buffer, midi);
}
void KirinHyphaProcessorBase::releaseResources()
{
    {   // A host may release off the message thread while the timer swaps the engine: its lock covers the clock's state too.
        const juce::ScopedLock engine (engineSwapLock);
        hostClockContinuity.reset();
       #if ! defined (KIRIN_HYPHA_U07Q)
        if (role == Role::Post) kirin_hypha_note_post_transport (hyphaHandle, false, false);
       #endif
    }
    // Play/stop reports and the input lamp expire with this audio lifecycle; the next real block renews them.
    liveInputPresent.store (false, std::memory_order_relaxed);
    // Preserve the record guard; the next native callback alone reports what its transport (incl. record bit) can prove.
    lastHostTransport.store (HostTransportReport::absent, std::memory_order_release);
    if (role == Role::Post) stoppedPeakHostNanos.store (0, std::memory_order_release);
   #if ! defined (KIRIN_HYPHA_U07Q)
    if (nativeHostContext.reaper.needsService()) retireHostTiming();
   #endif
    // B-141: releaseResources is an audio lifecycle callback, not user intent. Hosts may call it
    // around offline bounce/freeze; destroying the engine here drops Record state and makes the
    // editor fall back to Watch mid-bounce. Keep the handle alive until destructor or an
    // incompatible prepareToPlay rebuild.
    // Offline bounce end is not user intent either. Record stop authority stays with explicit
    // Stop/All Stop and the IO-thread idle timeout.
   #if defined (KIRIN_HYPHA_U07Q)
    qualification.invalidate();
   #endif
    signalMeasureCallback.invalidateForNativeRelease (SignalEnd::released);
#if defined (KIRIN_HYPHA_APP_REF_TRIAL) && ! KIRIN_HYPHA_PRE_DISPLAY
    appRefOutput.stop();
#endif
}

void KirinHyphaProcessorBase::updateTrackProperties (const TrackProperties& properties)
{
    // JUCE specifies this callback on the message thread. Keep only the host's human-readable
    // label; colour and all implementation identity remain outside Capture.
    hostTrackDisplayName = properties.name;
    liveCompare.candidate.trackHash.store (properties.name.isNotEmpty()
        ? hypha::live_compare::pairKeyForPreInstance (properties.name.toStdString()) : 0, std::memory_order_release);
    const juce::ScopedLock sl (handleLock);
    publishWatchTrackUnderHandleLock();
}

void KirinHyphaProcessorBase::hostComponentActivationChanged (bool active)
{
    if (role == Role::Post) stoppedPeakHostNanos.store (0, std::memory_order_release);
    // VST3 IComponent::setActive is distinct from transport/silence. Studio Pro uses this path
    // when the insert power button is changed, while releaseResources alone is too ambiguous
    // (sample-rate reconfigure / offline render / teardown). Rust applies the shared heartbeat
    // grace before publishing Bypassed, so transient host reconfiguration remains Inactive.
    const juce::ScopedLock sl (handleLock);
   #if defined (KIRIN_HYPHA_U07Q)
    if (! active) qualification.invalidate();
   #endif
    hostComponentActivation.observe (active);
    liveCompare.candidate.hostActive.store (active, std::memory_order_release);
    if (role == Role::Pre)
        if (const auto mapping = liveCompare.ring.borrowControl(); mapping && mapping->ring())
            mapping->ring()->header.candidate.hostInactive.store (!active, std::memory_order_release);
    if (hyphaHandle != nullptr)
        hostComponentActivation.publish (hyphaHandle, false);
}

bool KirinHyphaProcessorBase::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // No authoritative wrapper witness is passed by the product. Keep 5.1 closed.
    return kirin::surround_product_admission::supportsProduction (layouts);
}

#include "chain_trace/ChainTraceScope.h"
#include "ProcessorAudioCallback.h"

juce::AudioProcessorEditor* KirinHyphaProcessorBase::createEditor()
{
    refreshLicenseForUserAction();
    return new KirinHyphaEditor (*this);
}

bool KirinHyphaProcessorBase::hasEditor() const          { return true; }

juce::AudioProcessorParameter* KirinHyphaProcessorBase::getBypassParameter() const
{
    return bypassParam;
}

bool KirinHyphaProcessorBase::vst3ParameterBypassed() const noexcept
{
   #if defined (KIRIN_HYPHA_U07Q)
    return false; // ordinary editor preference only
   #else
    return wrapperType == wrapperType_VST3 && bypassParam != nullptr && bypassParam->get();
   #endif
}

bool KirinHyphaProcessorBase::pollMeasureResult (KirinMeasureResult& out) const
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr)
        return false;
    return kirin_hypha_poll_result (hyphaHandle, &out);
}


void KirinHyphaProcessorBase::setUseShortTermLoudness (bool shortTerm)
{
    if (persistShortTermLoudness.exchange (shortTerm, std::memory_order_acq_rel) == shortTerm)
        return;
    updateHostDisplay (ChangeDetails {}.withNonParameterStateChanged (true));
}

// --- B-072: POST pairing surface ---------------------------------------------------------

bool KirinHyphaProcessorBase::isRecording() const
{
    const juce::ScopedLock engine (engineSwapLock); // the Reference asks this from under its own locks
    if (hyphaHandle == nullptr)
        return false;
    return kirin_hypha_is_recording (hyphaHandle);
}

bool KirinHyphaProcessorBase::recordExclusionConflict() const
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr)
        return false;
    return kirin_hypha_record_exclusion_conflict (hyphaHandle);
}

juce::String KirinHyphaProcessorBase::recordErrorMessage() const
{
    // B-118 (③): io_thread 連続失敗の固定文言（G-115-29）。None は空 String（R-26 沈黙）。
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr)
        return {};
    char buf[128] = { 0 };
    if (kirin_hypha_record_error_message (hyphaHandle, buf, sizeof (buf)))
        return juce::String::fromUTF8 (buf);
    return {};
}

juce::String KirinHyphaProcessorBase::drainPairActionNotice()
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr)
        return {};
    char buf[128] = { 0 };
    if (kirin_hypha_drain_pair_action_notice (hyphaHandle, buf, sizeof (buf)))
    {
        const auto notice = juce::String::fromUTF8 (buf);
        if (notice == "Maximum 12 pairs reached")
            return "12 Record slots full. End one or wait.";
        return notice;
    }
    return {};
}

juce::String KirinHyphaProcessorBase::pathAnomalyMessage() const
{
    // B-128 (G-115-373 / D3): 当該 instance（hyphaHandle の instance_id）の anomaly を per-instance で
    // drain（materialize event は自 instance のみ / wall event は global）。文言あり=Some / 無し=空。
    const juce::ScopedLock sl (handleLock);
    char buf[256] = { 0 };
    if (kirin_hypha_drain_path_event (hyphaHandle, buf, sizeof (buf)))
        return juce::String::fromUTF8 (buf);
    return {};
}
bool KirinHyphaProcessorBase::licenseIsOs() const
{
    return cachedLicenseCode.load (std::memory_order_acquire) == 0;
}

void KirinHyphaProcessorBase::refreshLicenseForUserAction()
{
    const int observed = (int) kirin_hypha_load_license();
    // Missing or malformed identity is Unknown and must revoke OS-only actions immediately.
    // Retaining a previous OS observation here would turn the UI and the FFI gate fail-open.
    cachedLicenseCode.store (observed, std::memory_order_release);
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle != nullptr)
        kirin_hypha_set_license (hyphaHandle, (uint8_t) observed);
}
void KirinHyphaProcessorBase::stopPair()
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle != nullptr)
        kirin_hypha_stop (hyphaHandle);
}

// --- B-073: POST Δ readout ---------------------------------------------------------------

bool KirinHyphaProcessorBase::pollDelta (KirinDelta& out) const
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr)
        return false;
    return kirin_hypha_poll_delta (hyphaHandle, &out);
}



bool KirinHyphaProcessorBase::spectrumStats (KirinSpectrumStats& out) const
{
    if (role != Role::Post)
        return false;
    const juce::ScopedLock sl (handleLock);
    return hyphaHandle != nullptr && kirin_hypha_spectrum_stats (hyphaHandle, &out);
}

// --- B-054: PRE live name + LED pollers ---------------------------------------------------

void KirinHyphaProcessorBase::setPreName (const juce::String& name)
{
    // PRE self name == identity.name: persist it (chunk round-trip) AND push it live to the
    // io_thread via the FFI (sanitized to ASCII graphic + space / 16 there). Mirrors how the
    // egui PRE writes its shared name Arc; persistName keeps DAW save/load consistent.
    persistName = name;
#if KIRIN_HYPHA_GUIDE_TRANSPORT
    if (preDisplayController != nullptr)
        preDisplayController->setName (name);
#endif
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle != nullptr)
        kirin_hypha_set_pre_name (hyphaHandle, name.toRawUTF8());
}

bool KirinHyphaProcessorBase::measureAlive() const
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr)
        return false;
    return kirin_hypha_measure_alive (hyphaHandle);
}

bool KirinHyphaProcessorBase::recordAcknowledged() const
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr)
        return false;
    return kirin_hypha_record_acknowledged (hyphaHandle);
}

int KirinHyphaProcessorBase::signalStateLive() const
{
    // B-113: editor の表示分岐は Rust の signal_state を直読する。Measure Thread が heartbeat
    // 停止検出で Inactive へ上書きするため、processBlock 停止後に stale な Active を表示しない
    // （旧 B-073 lastSignalState キャッシュを置換）。
    // The parameter can update without any audio or transport callback.
    if (vst3ParameterBypassed()) return KIRIN_SIGNAL_STATE_BYPASSED;
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr)
        return 0; // Inactive（安全側 = ---）
    return (int) kirin_hypha_get_signal_state (hyphaHandle);
}

bool KirinHyphaProcessorBase::heartbeatLive() const
{
    // B-115: heartbeat 鮮度（processBlock が呼ばれている事実 / Measure Thread が publish）。
    // editor は `playing かつ live` で POST pair 変更をロックする（playing 凍結値の false-release
    // 防止 / signal_state とは別軸＝無音再生中も state=Inactive のため state を live の代用にしない）。
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr)
        return false; // 安全側 = live でない = ロックしない
    return kirin_hypha_heartbeat_live (hyphaHandle);
}

bool KirinHyphaProcessorBase::presetAvailable() const
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr)
        return false;
    return kirin_hypha_preset_available (hyphaHandle);
}

bool KirinHyphaProcessorBase::addMark (const juce::String& tag)
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle == nullptr)
        return false;
    return kirin_hypha_add_mark (hyphaHandle, tag.toRawUTF8());
}

// --- B-102: POST broadcast + candidate enumeration -----------------------------------------

void KirinHyphaProcessorBase::stopAll()
{
    const juce::ScopedLock sl (handleLock);
    if (hyphaHandle != nullptr)
        kirin_hypha_stop_all (hyphaHandle);
}

const juce::String KirinHyphaProcessorBase::getName() const
{
    return role == Role::Post ? "POST Kirin Hypha" : "PRE Kirin Hypha";
}

bool KirinHyphaProcessorBase::acceptsMidi() const        { return false; }
bool KirinHyphaProcessorBase::producesMidi() const       { return false; }
bool KirinHyphaProcessorBase::isMidiEffect() const       { return false; }
// A VST3 host may stop calling a silent, stopped plug-in that reports no tail (Cubase does by
// default). Stopped AUTO / SIGNAL need those calls, so VST3 asks to keep them; the A path is unchanged.
// AU keeps 0: Logic does not honour it for effects, and its bounce may wait for a reported tail.
double KirinHyphaProcessorBase::getTailLengthSeconds() const
{
    return wrapperType == wrapperType_VST3 ? std::numeric_limits<double>::infinity() : 0.0;
}

int KirinHyphaProcessorBase::getNumPrograms()            { return 1; }
int KirinHyphaProcessorBase::getCurrentProgram()         { return 0; }
void KirinHyphaProcessorBase::setCurrentProgram (int)    {}
const juce::String KirinHyphaProcessorBase::getProgramName (int) { return {}; }
void KirinHyphaProcessorBase::changeProgramName (int, const juce::String&) {}
