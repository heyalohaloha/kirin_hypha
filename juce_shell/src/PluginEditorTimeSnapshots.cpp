#include "PluginEditor.h"
#include "HyphaSnapshotSource.h"
#include <limits>
void KirinHyphaEditor::refreshTimeSnapshot()
{
    const auto started = juce::Time::getMillisecondCounterHiRes();
    if (started < nextTimeSnapshotMs) return;
    nextTimeSnapshotMs = started + 100.0;
    const auto range = observatoryView.historyRequest();
    const auto rate = observatoryView.meterSampleRateForSnapshot();
    const auto framesPerEntry = range.resolution == KIRIN_METER_HISTORY_10_HZ ? 0.1
        : range.resolution == KIRIN_METER_HISTORY_1_HZ ? 1.0 : 10.0;
   #if ! KIRIN_HYPHA_PRE_DISPLAY
    if (analysisPage == AnalysisPage::run)
    {
        const auto& frame = observatoryView.frameForPoll();
        const auto& meter = frame.meter;
        if (rate > 0.0 && observatoryView.target() == hypha::observatory::ObservationTarget::absolute)
        {
            const KirinTimeSnapshotRequestV2 request { 2, sizeof (request), sizeof (KirinTimeSnapshotV2),
                sizeof (KirinTimeHistoryEntryV2), static_cast<uint64_t> (range.maxEntries * framesPerEntry * rate),
                KIRIN_TIME_POST, range.resolution };
            KirinTimeSnapshotV2 packet {};
            std::vector<KirinTimeHistoryEntryV2> rows, unusedPsr;
            if (hypha::snapshots::Source (processorRef).time (request, packet, rows, unusedPsr,
                static_cast<unsigned> (range.maxOutputEntries), false) == KIRIN_SNAPSHOT_SUCCESS
                && packet.post_span.epoch == meter.measurement_epoch
                && packet.post_span.generation == meter.generation
                && packet.post_span.sample_rate == meter.sample_rate
                && packet.post_span.channels == meter.channels)
            {
                observatoryView.adoptRunHistory (packet.revision, rows);
                updateTimePageNavigation();
            }
        }
        const auto& summary = observatoryView.watchRunSummary();
        KirinWatchRunSummaryV1 wire {};
        // History and the meter frame arrive independently. Never borrow
        // a newly prepared rate/layout for a previously observed RUN.
        if (watchWindowId && ! informationBlockedByBlind() && summary.available()
            && frame.signal_state == KIRIN_SIGNAL_STATE_ACTIVE && frame.meter_stalled == 0u
            && meter.state == KIRIN_METER_SESSION_ACTIVE
            && summary.runs.back().measurementEpoch == meter.measurement_epoch
            && summary.runs.back().generation == meter.generation
            && summary.runs.back().lastObservedFrames <= meter.observed_frames
            && observatoryView.target() == hypha::observatory::ObservationTarget::absolute)
        {
            const auto& run = summary.runs.back();
            wire.epoch = run.measurementEpoch;
            wire.generation = run.generation;
            wire.run = run.runId;
            wire.first = run.firstObservedFrames;
            wire.last = run.lastObservedFrames;
            wire.observations = run.observationCount;
            wire.rate = meter.sample_rate;
            wire.channels = meter.channels;
            wire.exact_timeline = summary.exactTimeline ? 1u : 0u;
            constexpr auto missing = std::numeric_limits<double>::quiet_NaN();
            const std::array<hypha::run_summary::Range, 4> ranges { run.momentary, run.shortTerm, run.psr, run.correlation };
            for (size_t i = 0; i < ranges.size(); ++i)
            {
                const auto& r = ranges[i];
                wire.range[i][0] = r.available ? r.minimum : missing;
                wire.range[i][1] = r.available ? r.maximum : missing;
                wire.range[i][2] = r.available ? r.mean : missing;
            }
            wire.maximum_true_peak = run.truePeakAvailable ? run.maximumTruePeak : missing;
            wire.clip_events[0] = run.clipEvents[0];
            wire.clip_events[1] = run.clipEvents[1];
        }
        processorRef.stageWatchRunSummary (watchWindowId, wire.run ? &wire : nullptr);
        return;
    }
   #endif
    if (rate <= 0.0) return;
    const auto target = ! isPost ? KIRIN_TIME_PRE
        : observatoryView.target() == hypha::observatory::ObservationTarget::delta
            ? KIRIN_TIME_DELTA : KIRIN_TIME_POST;
    const KirinTimeSnapshotRequestV2 request { 2, sizeof (request), sizeof (KirinTimeSnapshotV2),
        sizeof (KirinTimeHistoryEntryV2), static_cast<uint64_t> (range.maxEntries * framesPerEntry * rate),
        static_cast<uint32_t> (target), range.resolution };
    KirinTimeSnapshotV2 packet {};
    std::vector<KirinTimeHistoryEntryV2> main, psr;
    const auto showPsr = observatoryView.presentationContext().density != hypha::observatory::Density::compact;
    if (hypha::snapshots::Source (processorRef).time (request, packet, main, psr,
            static_cast<unsigned> (range.maxOutputEntries), showPsr) == KIRIN_SNAPSHOT_SUCCESS)
        observatoryView.setTimeSnapshot (packet, std::move (main), std::move (psr), started,
            juce::Time::getMillisecondCounterHiRes(), showPsr, processorRef.hostCycleForDisplay());
}
