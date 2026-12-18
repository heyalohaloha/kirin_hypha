#include "PluginProcessor.h"
#include "HyphaClockSourceContract.h"
#include <limits>
#include <utility>

static_assert (std::atomic<bool>::is_always_lock_free
               && std::atomic<std::uint64_t>::is_always_lock_free,
               "Audio Thread host-state notifications must remain lock-free");

hypha::HostProcessClock KirinHyphaProcessorBase::readHostProcessClock() const
{
    // The chain timing ends where POST's callback begins, so this is the callback's first reading.
   #if defined (KIRIN_HYPHA_U07Q)
    const auto callbackNanos = hypha::u07q::callbackStartNanos();
    bool playing = false;
   #else
    const std::uint64_t callbackNanos = role == Role::Post ? hypha::live_compare::callbackWallNanos() : 0;
    bool playing = false;
   #endif
    bool recording = false, transportReported = false;
    bool hasPosition = false;
    uint8_t clockSource = KIRIN_HYPHA_CLOCK_UNKNOWN;
    int64_t positionSamples = 0;
    bool hasClockEnd = false;
    int64_t clockStartSamples = 0;
    int64_t clockEndSamples = 0;
    uint8_t presentationSource = KIRIN_HYPHA_PRESENTATION_SOURCE_UNKNOWN;
    bool inputPresentationValid = false;
    uint32_t inputPresentationSamples = 0;
    bool outputPresentationValid = false;
    uint32_t outputPresentationSamples = 0;
    bool looping = false;
    hypha::HostAuxiliaryClock auxiliary;
    hypha::Vst3RawBlockTiming vst3BlockTiming;
    hypha::live_compare::LoopContext loop;
    // Only the immediately preceding block may vouch for a held VST3 clock (see below).
    const auto previousMirror = std::exchange (stoppedVst3Mirror, {});
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition())
        {
            transportReported = true;
           #if KIRIN_HYPHA_AU_CLOCK_PROVENANCE
            // AU supplies a render timestamp even when the transport callback fails.
            if (wrapperType == juce::AudioProcessor::wrapperType_AudioUnit)
                transportReported = pos->getKirinPlayingReported();
           #endif
            playing = pos->getIsPlaying();
            recording = pos->getIsRecording();
            looping = pos->getIsLooping();
            const auto points = pos->getLoopPoints();
            const auto ppq = pos->getPpqPosition(), bpm = pos->getBpm();
            if (points && ppq && bpm)
            {
                loop.valid = true;
                loop.ppq = *ppq; loop.bpm = *bpm;
                loop.start = points->ppqStart; loop.end = points->ppqEnd;
            }
            // The host's loop-playback setting alone names no loop: with no selection the range
            // is empty and playback is linear, and a real wrap breaks project linearity anyway.
            loop.active = looping && loop.hasRange();
            if (const auto timeSamples = pos->getTimeInSamples())
            {
                hasPosition = true;
                positionSamples = *timeSamples;
                clockSource = KIRIN_HYPHA_CLOCK_PROJECT_TIMELINE;
               #if KIRIN_HYPHA_AU_CLOCK_PROVENANCE
                // Processor.cpp is shared by the AU and VST3 products. JucePlugin_Build_AU is
                // therefore true in this translation unit even for a VST3 instance and cannot
                // identify the active wrapper. Read the AU-only provenance marker only for an
                // actual Audio Unit v2 instance; VST3 always keeps the host project timeline.
                if (wrapperType == juce::AudioProcessor::wrapperType_AudioUnit
                    && hypha::clock_source_contract::audioUnitV2UsesRenderTimeline (
                        pos->getKirinAuUsesHostTransportTimeline()))
                    clockSource = KIRIN_HYPHA_CLOCK_AUDIO_RENDER_TIMELINE;
               #endif
            }
           #if KIRIN_HYPHA_PRESENTATION_CLOCK
           #if JUCE_WINDOWS
            if (wrapperType == juce::AudioProcessor::wrapperType_VST3)
            {
                vst3BlockTiming.processMode = pos->getKirinVst3ProcessMode();
                if (const auto systemTime = pos->getHostTimeNs())
                {
                    vst3BlockTiming.systemTimeNs = *systemTime;
                    vst3BlockTiming.systemTimeValid = true;
                }
            }
           #endif
            const auto auxiliarySource = pos->getKirinAuxiliaryClockSource();
            if (auxiliarySource >= 1 && auxiliarySource <= 3)
            {
                auxiliary.source = static_cast<hypha::AuxiliaryClockSource> (auxiliarySource);
                if (const auto samples = pos->getKirinAuxiliaryClockSamples())
                {
                    auxiliary.samples = *samples;
                    auxiliary.valid = true;
                }
            }
            const auto wrapperSource = pos->getKirinPresentationLatencySource();
            if (wrapperSource == KIRIN_HYPHA_PRESENTATION_SOURCE_VST3
                || wrapperSource == KIRIN_HYPHA_PRESENTATION_SOURCE_AUDIO_UNIT_V2)
                presentationSource = (uint8_t) wrapperSource;
            const auto readPresentationLatency = [] (const auto& value, bool& valid, uint32_t& samples)
            {
                if (value.hasValue() && *value >= 0
                    && *value <= (int64_t) std::numeric_limits<uint32_t>::max())
                {
                    valid = true;
                    samples = (uint32_t) *value;
                }
            };
            readPresentationLatency (pos->getKirinInputPresentationLatencySamples(),
                                     inputPresentationValid, inputPresentationSamples);
            readPresentationLatency (pos->getKirinOutputPresentationLatencySamples(),
                                     outputPresentationValid, outputPresentationSamples);
           #endif
            // 12-18 Studio Pro 8 (macOS VST3) flags continuous time valid while stopped, but every
            // stopped block repeats the project position there: a timeline, not a render clock, so
            // no block ever follows the last. On the second such block the stopped VST3 takes the
            // relative path of a host without continuous time. An advancing clock is never touched.
            if (wrapperType == juce::AudioProcessor::wrapperType_VST3
                && auxiliary.source == hypha::AuxiliaryClockSource::vst3Continuous)
            {
                const bool mirrors = auxiliary.valid && ! playing && hasPosition
                    && auxiliary.samples == positionSamples;
                const bool held = mirrors && previousMirror.valid && previousMirror.samples == auxiliary.samples;
                if (mirrors) stoppedVst3Mirror = auxiliary;
                if (held) auxiliary = { 0, hypha::AuxiliaryClockSource::vst3Continuous, false };
            }
        }
    static_assert (std::atomic<HostTransportReport>::is_always_lock_free);
    lastHostTransport.store (!transportReported ? HostTransportReport::absent
        : playing ? HostTransportReport::playing : HostTransportReport::stopped, std::memory_order_release);
    lastHostRecording.store (recording, std::memory_order_release);
    hostProcessHeartbeat.fetch_add (1u, std::memory_order_release);
    // JUCE exposes loop points in PPQ, not the exact exported WAV sample range. Do not
    // promote those values to wav_clock_native; render span remains a lower-trust fallback
    // until a host-supplied native sample range exists.
    const hypha::HostProcessClock clock { playing, hasPosition, clockSource, positionSamples, hasClockEnd,
             clockStartSamples, clockEndSamples, presentationSource,
             inputPresentationValid, inputPresentationSamples,
             outputPresentationValid, outputPresentationSamples, loop, auxiliary, callbackNanos, vst3BlockTiming };
    // Release PRE never issues a capture request. Keep its Audio Thread free of an otherwise
    // unused snapshot write while retaining both-role clock diagnostics in Debug validation.
   #if JUCE_DEBUG
    const bool publishClockProbe = true;
   #else
    const bool publishClockProbe = role == Role::Post;
   #endif
    if (publishClockProbe)
        hostClockProbe.publish (clock, preparedFormat.sampleRate,
            static_cast<std::uint32_t> (getBlockSize()),
            static_cast<std::uint32_t> (getTotalNumInputChannels()), auxiliary);
    return clock;
}
