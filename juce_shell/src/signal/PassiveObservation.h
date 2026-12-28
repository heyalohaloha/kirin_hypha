#pragma once
#include "ProductSignalApi.h"
#include "MeasuredStoppedCadenceProducerV2.h"
#include "../HostProcessClock.h"
#include <atomic>
namespace hypha::signal_product
{
// One native callback writer per endpoint. A stopped VST3 may announce
// readiness for a *new* relative pair; this does not assign a sample offset.
// A source transition invalidates the old generation before publishing it.
class PassiveObservation
{
    static_assert (std::atomic<Word>::is_always_lock_free);
    std::atomic<Word> revision {}, seen {}, epoch {}, tick {}, shape {};
    // Diagnostic-only AU facts, under the same publication revision.
    std::atomic<Word> auObservedAt {}, auReason {};
    NativeBlockFacts previous {};
    Word generation {}, since {}, priorFrames {};
    bool previousVstSizeOnlyChange {};
    bool recoveringFormat {}; // sole callback writer; explanation only
   #if JUCE_WINDOWS || JUCE_MAC
    std::atomic<Word> cubaseWatch {}, cubaseRunBlocks {}, cubaseRenderEnd {}, cubasePosition {};
    std::atomic<Word> cubaseSystemTime {}, cubaseSystemTimeValid {};
    Word stoppedRenderBlocks {};
    MeasuredStoppedCadenceProducerV2 measuredCadence;
   #endif
public:
    enum class ReadState : Word {
        gathering, fresh, changing, noRecentCallback, playing, transport,
        projectPosition, renderClock, format, recordingOrBypass, output, offlineRender, formatTransition, variableVstQuantum
    };
    ReadState lastReason() const noexcept { return static_cast<ReadState> (auReason.load()); }
    bool supportedFormat() const noexcept
    {
        const auto wrapper = (shape.load() >> 36) & 15;
        return ! revision.load() || (wrapper >= 1 && wrapper <= 3);
    }
    bool observeNativeBlock (const NativeBlockFacts& f,
                             const Vst3RawBlockTiming& vst3 = {}) noexcept
    {
       #if ! JUCE_WINDOWS && ! JUCE_MAC
        (void) vst3;
       #endif
        const auto required = f.wrapper == 1 ? 2 : f.wrapper == 2 ? 1 : 3;
        const bool relative = stoppedPairFormat (f.wrapper) && f.source == 0;
        const bool valid = f.wrapper >= 1 && f.wrapper <= 3 && (relative || f.source == required)
            && f.tick && f.prepare && f.frames && f.frames <= 4096 && f.rate >= 8000 && f.rate <= 384000
            && f.channels && f.channels <= 2 && (f.precision == 32 || f.precision == 64)
            && (relative || (f.render >= 0 && f.render <= INT64_MAX - f.frames)) && f.positionValid == 1
            && f.transport == 1 && f.recording == 1 && ! f.offline && ! f.bypass && ! f.busy;
        const bool observedShapeChange = valid && previous.tick && f.wrapper == previous.wrapper
            && (f.prepare != previous.prepare || f.frames != previous.frames || f.rate != previous.rate
                || f.channels != previous.channels || f.precision != previous.precision);
        // Explanation only. Do not infer a device buffer or authorize emission from callback sizes.
        const bool vstSizeOnly = observedShapeChange && f.wrapper == 2 && f.frames != previous.frames
            && f.prepare == previous.prepare && f.rate == previous.rate && f.channels == previous.channels
            && f.precision == previous.precision && f.source == previous.source;
        const bool varyingVstQuantum = vstSizeOnly && previousVstSizeOnlyChange;
        previousVstSizeOnlyChange = vstSizeOnly;
        const bool continues = valid && previous.tick && f.tick > previous.tick
            && f.tick - previous.tick < 100000000 && previous.prepare == f.prepare
            && previous.wrapper == f.wrapper && (relative || previous.render + previous.frames == f.render)
            && previous.position == f.position
            && previous.source == f.source && previous.frames == f.frames && previous.rate == f.rate
            && previous.precision == f.precision && previous.channels == f.channels;
        if (! continues)
        {
            if (generation != UINT64_MAX) ++generation;
            since = f.tick;
            priorFrames = 0;
        }
        else if (relative && priorFrames < f.rate)
            priorFrames += previous.frames;
        const bool stable = continues && generation != UINT64_MAX && (! relative
            || (priorFrames >= (f.rate + 1u) / 2u && f.tick - since >= 500000000));
        recoveringFormat = valid && ! stable && (observedShapeChange || (continues && recoveringFormat));
        previous = valid ? f : NativeBlockFacts {};
        revision.fetch_add (1);
       #if JUCE_WINDOWS || JUCE_MAC
        // Only a genuinely reported continuous native clock; the relative
        // stopped-pair marker is not a shared render position.
        // Steinberg kRealtime is 0. Unknown, prefetch and offline cannot
        // contribute even when the host also supplied a continuous clock.
        const bool armed = cubaseWatch.load();
        const bool nativeStopped = armed && valid && f.wrapper == 2 && f.source == required
            && f.position >= 0 && vst3.processMode == 0;
        if (armed)
            measuredCadence.record ({f.render >= 0 ? static_cast<Word> (f.render) : 0, vst3.systemTimeNs,
                                      f.tick, f.frames}, nativeStopped && vst3.systemTimeValid, continues);
        if (nativeStopped)
        {
            stoppedRenderBlocks = continues && stoppedRenderBlocks
                ? std::min (ObservedStoppedGeometryV1::requiredBlocks, stoppedRenderBlocks + 1) : 1;
            cubaseRenderEnd.store (static_cast<Word> (f.render) + f.frames);
            cubasePosition.store (static_cast<Word> (f.position));
            cubaseSystemTime.store (vst3.systemTimeValid ? vst3.systemTimeNs : 0);
            cubaseSystemTimeValid.store (vst3.systemTimeValid ? 1 : 0);
        }
        else { stoppedRenderBlocks = 0; cubaseSystemTimeValid.store (0); }
        cubaseRunBlocks.store (stoppedRenderBlocks);
       #endif
        {
            // Never infer stop or project position from the render timestamp. Every format names its
            // first obstruction, so a host that withholds stopped processing is not reported as only "not ready".
            const auto why = stable ? ReadState::fresh
                : f.offline ? ReadState::offlineRender
                : f.bypass || f.recording == 2 ? ReadState::recordingOrBypass
                : f.transport == 2 ? ReadState::playing
                : f.transport != 1 || f.recording != 1 ? ReadState::transport
                : f.positionValid != 1 ? ReadState::projectPosition
                : ! relative && (f.source != required || f.render < 0 || f.render > INT64_MAX - f.frames) ? ReadState::renderClock
                : f.busy ? ReadState::output
                : ! f.prepare || ! f.frames || f.frames > 4096 || f.rate < 8000 || f.rate > 384000
                  || ! f.channels || f.channels > 2 || (f.precision != 32 && f.precision != 64) ? ReadState::format
                : varyingVstQuantum ? ReadState::variableVstQuantum
                : recoveringFormat ? ReadState::formatTransition : ReadState::gathering;
            auObservedAt.store (f.tick);
            auReason.store (static_cast<Word> (why));
        }
        tick.store (stable ? f.tick : 0);
        seen.store (f.prepare);
        epoch.store (generation);
        shape.store (f.rate | (Word (f.frames) << 20) | (Word (f.wrapper) << 36)
                     | (Word (f.channels) << 40) | (Word (f.precision) << 48) | (Word (relative ? KIRIN_HYPHA_CLOCK_STOPPED_PAIR : f.source) << 56));
        revision.fetch_add (1);
        return stable;
    }
    // No callback at all for a second: the DAW stopped calling, whatever the last block said.
    bool silent (Word now) const noexcept
    {
        const auto last = auObservedAt.load();
        return last && now > last && now - last >= 1000000000;
    }
    bool read (HostEvidence& h, Word now, ReadState* why = nullptr) const noexcept
    {
        const auto start = revision.load(), bits = shape.load(), when = tick.load();
        h.prepare = seen.load(); h.clockEpoch = epoch.load();
        h.rate = static_cast<std::uint32_t> (bits & 0xfffff);
        h.frames = static_cast<std::uint32_t> ((bits >> 20) & 0xffff);
        h.wrapper = static_cast<std::uint8_t> ((bits >> 36) & 15);
        h.channels = static_cast<std::uint8_t> (bits >> 40);
        h.precision = static_cast<std::uint8_t> (bits >> 48);
        h.clockSource = static_cast<std::uint8_t> (bits >> 56);
        const auto last = why ? auObservedAt.load() : 0;
        const auto blocked = why ? auReason.load() : 0;
        const bool consistent = start && ! (start & 1) && revision.load() == start;
        const auto recent = [now] (Word at) { return at && now >= at && now - at < 100000000; };
        const bool ready = consistent && recent (when);
        if (why)
            *why = ready ? ReadState::fresh : ! start ? ReadState::noRecentCallback
                : ! consistent ? ReadState::changing
                : ! recent (last) ? ReadState::noRecentCallback
                : static_cast<ReadState> (blocked);
        return ready;
    }
   #if JUCE_WINDOWS || JUCE_MAC
    void armCubaseGeometryObservation() noexcept { cubaseWatch.store (1); }

    bool mightHaveMeasuredStoppedCadence (const HostEvidence& expected, Word now) const noexcept
    {
        return expected.wrapper == 2 && expected.clockSource == 1
            && measuredCadence.mightHaveFreshWindow (now);
    }

    bool readMeasuredStoppedCadence (const HostEvidence& expected, Word now,
        MeasuredStoppedCadenceProducerV2::Window& result, Word* stoppedPosition = nullptr) const noexcept
    {
        const auto start = revision.load();
        HostEvidence current {};
        MeasuredStoppedCadenceProducerV2::Window snapshot {};
        if (! start || (start & 1) || ! read (current, now) || current.wrapper != 2 || current.clockSource != 1
            || current.prepare != expected.prepare || current.clockEpoch != expected.clockEpoch
            || current.frames != expected.frames || current.rate != expected.rate
            || current.channels != expected.channels || current.precision != expected.precision
            || ! measuredCadence.copyUnderPassiveRevision (now, snapshot))
            return false;
        const auto position = cubasePosition.load();
        if (revision.load() != start) return false;
        result = snapshot;
        if (stoppedPosition) *stoppedPosition = position;
        return true;
    }

    bool readCubaseGeometry (const HostEvidence& expected, std::uint32_t pid,
                             Word now, ObservedStoppedGeometryV1& result,
                             Vst3RawBlockTiming* timing = nullptr) const noexcept
    {
        const auto start = revision.load();
        HostEvidence current {};
        if (! pid || ! read (current, now) || current.wrapper != 2 || current.clockSource != 1
            || current.prepare != expected.prepare || current.clockEpoch != expected.clockEpoch) return false;
        const auto blocks = cubaseRunBlocks.load(), end = cubaseRenderEnd.load();
        const auto position = cubasePosition.load(), at = tick.load();
        const auto systemTime = cubaseSystemTime.load(), hostTimeValid = cubaseSystemTimeValid.load();
        const auto span = Word (current.frames) * ObservedStoppedGeometryV1::requiredBlocks;
        if (revision.load() != start || blocks != ObservedStoppedGeometryV1::requiredBlocks
            || ! span || end < span || ! at || now < at || now - at >= 100000000) return false;
        result = { current.prepare, current.clockEpoch, at, end - span, end, position,
                   pid, current.rate, current.frames, current.clockSource, current.channels, current.precision,
                   CubaseSchedulingMode::realtime, true };
        // Host nanoseconds are observational only, not a shared clock ID.
        if (timing) *timing = { 0, hostTimeValid ? systemTime : 0, hostTimeValid != 0 };
        return true;
    }
   #endif
};
}
