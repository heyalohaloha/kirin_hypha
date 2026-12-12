#include "ReferenceVerifiedReader.h"
#include "ReferenceSourceSnapshot.h"
#include "ReferenceVisualObservation.h"
#include "ReferenceWatchMeters.h"
#include "ReferenceTestCommitObserver.h"
#include "ReferenceTargetPeakWindow.h"
#include "ReferenceVisualAudio.h"
#include "ReferenceVisualPreferences.h"
#include <algorithm>
#include <cmath>
#include <cstring>
namespace hypha::reference_audition
{
namespace
{
std::atomic<std::uint64_t> nextBoardOwner { 1 }; // assigned once outside the audio callback
}
VisualObservation::VisualObservation (Binding callback, std::shared_ptr<ReferenceAnalysis> owner)
    : juce::Thread ("Reference view"), analysis (std::move (owner)), binding (std::move (callback)),
      boardOwner (nextBoardOwner.fetch_add (1, std::memory_order_relaxed)), targetPeaks (std::make_unique<TargetPeakWindow>())
{ formats.registerBasicFormats(); startThread (juce::Thread::Priority::low); }
VisualObservation::~VisualObservation()
{
    setPresented (false); signalThreadShouldExit(); notify(); stopThread (-1);
    clearMeters(); admission.reset();
}
namespace
{
bool finiteSamples (const float* data, size_t count) noexcept
{
    for (size_t index = 0; index < count; ++index)
        if (! std::isfinite (data[index])) return false;
    return true;
}
}
void VisualObservation::configure (double sampleRate, int channels)
{
    const int rate = std::isfinite (sampleRate) && sampleRate >= 8000.0 && sampleRate <= 768000.0
        ? int (std::llround (sampleRate)) : 0;
    const juce::ScopedLock lock (controlLock);
    if (configuredRate == rate && configuredChannels == channels) return;
    accepting.store (false, std::memory_order_release);
    boardWanted.store (false, std::memory_order_release);
    configuredRate = rate; configuredChannels = channels;
    generation.fetch_add (1, std::memory_order_acq_rel);
    formatChanges.fetch_add (1, std::memory_order_release);  // A FROM START は形式が替わった時に空にする
    notify();
}
void VisualObservation::setPresented (bool value)
{
    const juce::ScopedLock lock (controlLock);
    if (presented == value) return;
    presented = value;
    accepting.store (false, std::memory_order_release);
    generation.fetch_add (1, std::memory_order_acq_rel);
    if (!value) { boardWanted.store (false, std::memory_order_release); admission.reset(); }
    notify();
}
void VisualObservation::pauseAdmission()
{
    const juce::ScopedLock lock (controlLock);
    paused = true; accepting.store (false, std::memory_order_release);
    boardWanted.store (false, std::memory_order_release);
    generation.fetch_add (1, std::memory_order_acq_rel);
    admission.reset();
    notify();
}
void VisualObservation::resumeObservation()
{
    const juce::ScopedLock lock (controlLock);
    paused = false;
    notify();
}
void VisualObservation::beginBoardRecord (int clock) noexcept
{
    // Only production's paired render closes the current batch. An observer
    // used without render still releases the previous ordinary A at the next callback.
    if (boardRecordOpen()) finishBoardRecord ({}, 0, 0);
    if (boardWanted.load (std::memory_order_acquire) && (clock == 1 || clock == 2))
    {
        rtBoardClock = clock;
        rtBoardBatchDropped = false;
        rtBoardBegin = rtBoardEnd = writeIndex.load (std::memory_order_relaxed);
    }
}
void VisualObservation::finishBoardRecord (BoardRenderedGain proof, int slot, std::int64_t host) noexcept
{
    if (!boardRecordOpen()) return;
    const auto role = slot == 2 ? KIRIN_REF_BOARD_ROLE_C : slot == 1 ? KIRIN_REF_BOARD_ROLE_V : 0u;
    constexpr auto limit = std::numeric_limits<std::int64_t>::max() / 4;
    if (!rtBoardBatchDropped && boardWanted.load (std::memory_order_acquire)
        && role != 0 && proof.mapping != 0 && std::isfinite (proof.linear) && proof.linear > 0.0f
        && proof.sourceStart >= 0 && proof.sourceStart <= limit && host >= -limit && host <= limit)
        for (auto i = rtBoardBegin; i != rtBoardEnd; i = (i + 1) % queueSize)
        {
            auto& block = (*queue)[i];
            if (block.position < -limit || block.position > limit) continue;
            const auto offset = block.position - host;
            if (offset < 0 || offset >= 8192) continue;
            block.boardGain = proof.linear;
            block.boardStamp = { proof.sourceStart + offset, proof.mapping, role, std::uint32_t (rtBoardClock) };
        }
    // Publish the already copied A and optional scalar witness together. No
    // second PCM copy, synchronization wait, or second queue is involved.
    rtBoardClock = 0;
    writeIndex.store (rtBoardEnd, std::memory_order_release);
}
void VisualObservation::enqueue(const float* pcm,int frames,int channels,std::int64_t position,std::uint64_t epoch,std::uint64_t discontinuity) noexcept
{
    if(!epoch || epoch!=inputGeneration() || frames<1 || frames>256 || channels<1 || channels>2) return;
    const auto write = boardRecordOpen() ? rtBoardEnd : writeIndex.load (std::memory_order_relaxed);
    const auto next = (write+1)%queueSize;
    if(next==readIndex.load(std::memory_order_acquire))
    {
        ++rtDiscontinuity;
        if (boardRecordOpen() && !rtBoardBatchDropped)
        {
            rtBoardBatchDropped = true;
            boardOverflowEpoch.fetch_add (1, std::memory_order_release);
        }
        return;
    }
    auto& block=(*queue)[write]; block.position=position; block.frames=frames; block.channels=channels;
    block.discontinuity=discontinuity+rtDiscontinuity; block.generation=epoch;
    block.boardGain = 0.0f; // Unstamped blocks do not ask the second meter to do work.
    block.boardOverflowEpoch = boardOverflowEpoch.load (std::memory_order_relaxed);
    std::copy_n(pcm,size_t(frames*channels),block.pcm.data());
    if (boardRecordOpen()) rtBoardEnd = next;
    else writeIndex.store(next,std::memory_order_release);
}
std::shared_ptr<const VisualTimeline> VisualObservation::snapshot() const
{ const juce::ScopedLock lock (snapshotLock); return published; }
std::shared_ptr<const ReferenceWatchMeterReceipt> VisualObservation::watchMeters(const VisualTimeline& view) const noexcept
{
    const auto& receipt = view.watchMeters;
    return receipt && boardWanted.load (std::memory_order_acquire) && receipt->overflowEpoch == boardOverflowEpoch.load (std::memory_order_acquire)
        && receipt->summary.identity[4] == inputGeneration() ? receipt : nullptr;
}

void VisualObservation::refreshWatchMeters(const ReferenceBoardObservation& board, bool wanted, double now)
{
    ReferenceWatchMeterReceipt candidate;
    if (!wanted || !board.readWatchMeters (candidate))
    {
        if (timeline.watchMeters) { timeline.watchMeters.reset(); dirty = true; }
        return;
    }
    // A missing report can retire the display, but it cannot cause the same
    // underlying board sequence to acquire a new observation time after recovery.
    if (lastWatchMeters && candidate.sameObservation (*lastWatchMeters)) return;
    candidate.observedAtMs = now; candidate.overflowEpoch = workerBoardOverflowEpoch;
    lastWatchMeters = std::make_shared<const ReferenceWatchMeterReceipt> (std::move (candidate));
    timeline.watchMeters = lastWatchMeters;
    dirty = true;
}

void VisualObservation::publish()
{
    // 図の窓の A の要約（窓を替えても測ったものは捨てず、覚えている分から集計し直す）。
    timeline.aKirin = kirinMeter.window (std::clamp (timeline.binding.aDisplayWindowBlocks, 1, aWindowMaximumBlocks));
    timeline.aTargetLoudness = targetPeaks->levels (timeline.aKirin ? timeline.aKirin->frames : 0);
    timeline.aTargetTruePeak = targetPeaks->window (timeline.aKirin ? timeline.aKirin->frames : 0);
    // SONG の A：見ている間だけ集計する（区切りが 18,000 あると重いので 1 秒に 1 回。空になった時はすぐ）。
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (! timeline.binding.songWanted) timeline.aSong.reset();
    else if (aSongMeter.revision() != aSongRevision || ! timeline.aSong)
        if (now >= aSongNextMs || aSongMeter.slotsHeld() == 0 || ! timeline.aSong)
        { timeline.aSong = aSongMeter.summary(); aSongRevision = aSongMeter.revision(); aSongNextMs = now + 1000.0; }
    timeline.aPairKirin = pairAMeter.window (300);
    timeline.aTicks = aTickMeter.bins();
    timeline.aTickChannels = aTickMeter.channels();
    timeline.aPairTicks = pairATicks.bins();
    timeline.vPairTicks = pairVTicks.bins();
    timeline.pairTickChannels = pairATicks.channels();
    if (printMeter.ticksHeld() >= 30 && printEndSample >= 0)  // 3 秒から（照合は 10 秒ぶん鳴ってから答える）
    {
        timeline.aFingerprint = std::make_shared<const KirinFingerprint> (printMeter.fingerprint (300));
        timeline.aFingerprintEndTick = (printEndSample - printMeter.pendingSamples()) / std::max (1, runRate / 10) - 1;
    }
    else { timeline.aFingerprint.reset(); timeline.aFingerprintEndTick = -1; }
    timeline.vPairKirin = pairVMeter.window (300);
    timeline.watchAEnd.retain (timeline.aKirin ? kirinExpected - kirinMeter.pendingSamples() : -1, now);
    const auto matchedTicks = timeline.aPairTicks && timeline.vPairTicks
        && timeline.aPairTicks->size() == timeline.vPairTicks->size()
        && pairATicks.pendingSamples() == pairVTicks.pendingSamples();
    timeline.watchPairTickEnd.retain (matchedTicks ? pairKirinExpected - pairATicks.pendingSamples() : -1, now);
    const auto matchedTone = timeline.aPairKirin && timeline.vPairKirin
        && timeline.aPairKirin->frames == timeline.vPairKirin->frames
        && pairAMeter.pendingSamples() == pairVMeter.pendingSamples();
    timeline.watchPairToneEnd.retain (matchedTone ? pairKirinExpected - pairAMeter.pendingSamples() : -1, now);
    ++timeline.revision; dirty = false;
    auto next = std::make_shared<const VisualTimeline> (timeline);
    const juce::ScopedLock lock (snapshotLock); published = std::move (next);
    KIRIN_REFERENCE_COMMIT_FOR_TEST();
}
void VisualObservation::clearMeters()
{
    pairAMeter.reset(); pairVMeter.reset(); pairKirinExpected = -1;
    pairATicks.reset(); pairVTicks.reset();
    timeline.watchPairTickEnd = timeline.watchPairToneEnd = {};
    kirin_reference_visual_drop (aMeter); kirin_reference_visual_drop (bMeter);
    aMeter = bMeter = nullptr; expected = -1; completeBin = false; measuring = false;
}
bool VisualObservation::resetMeters()
{
    clearMeters(); ++timeline.pass; dirty = true;
    aMeter = kirin_reference_visual_create (uint32_t (timeline.binding.hostRate), uint32_t (timeline.binding.channels));
    bMeter = kirin_reference_visual_create (uint32_t (timeline.binding.hostRate), uint32_t (timeline.binding.channels));
    return aMeter && bMeter;
}
// A（この Block は DAW の入力）を、Kirin OS が参照曲の Cue に残す値と同じ定義で測る。
// 途切れ（位置の飛び・discontinuity）では窓を捨てる（シークの後の窓は新しい位置から）。有限でない値（壊れた
// 入力）は測らずに窓を捨てる（K 特性のフィルタの状態や FFT に NaN を残さない）。
void VisualObservation::consumeKirin (const Block& block, int rate)
{
    if (! kirinMeter.configuredFor (rate, block.channels))
    {
        if (! kirinMeter.configure (rate, block.channels, aWindowMaximumBlocks)) return;
        aTickMeter.reset(); targetPeaks->reset();
        aSongMeter.configure (rate, block.channels);
    }
    if (! printMeter.configuredFor (rate, block.channels) && ! printMeter.configure (rate, block.channels, 300)) return;
    if (! finiteSamples (block.pcm.data(), size_t (block.frames * block.channels)))
    { kirinMeter.reset(); targetPeaks->reset(); printMeter.reset(); aTickMeter.reset(); aSongMeter.interrupt(); kirinExpected = -1; dirty = true; return; }
    if (block.position != kirinExpected || block.discontinuity != kirinDiscontinuity)
    { kirinMeter.reset(); targetPeaks->reset(); printMeter.reset(); aTickMeter.reset(); aSongMeter.interrupt(); }  // SONG も同じ途切れで
    kirinDiscontinuity = block.discontinuity;
    if (! aWindowCatchingUp)
    {
        // Start both summaries at RESET's boundary; the continuous range history keeps its own clock.
        kirinMeter.push (block.pcm.data(), block.frames);
        aSongMeter.push (block.pcm.data(), block.frames, block.position, block.discontinuity);
        targetPeaks->push (block.pcm.data(), block.frames, rate, block.channels);
    }
    printMeter.push (block.pcm.data(), block.frames);
    aTickMeter.push (block.pcm.data(), block.frames, rate, block.channels);
    printEndSample = block.position + block.frames;
    kirinExpected = block.position + block.frames;
    dirty = true;
}
void VisualObservation::consumePair (const Block& block, ReferenceBoardObservation& board,
                                     const ReferenceAnalysis::Lease& lease)
{
    const auto& map = timeline.binding;
    std::int64_t position = 0;
    if (!map.mapPosition (block.position, position)) { board.retire(); clearMeters(); return; }
    const auto end = VisualTimeline::outputSample (map.source->audio.totalSampleFrames,
        map.source->audio.sampleRateHz, map.hostRate);
    if (position < 0 || position >= end || block.channels != map.channels) { board.retire(); clearMeters(); return; }
    if (position != expected || block.discontinuity != previousDiscontinuity || !aMeter)
        if (!resetMeters()) { board.retire(); return; }
    // 同じ区間の A と V を同じフレームで測る（途切れたら両方とも新しい窓から）。
    if ((pairAMeter.configuredFor (int (map.hostRate), block.channels) || pairAMeter.configure (int (map.hostRate), block.channels, 300))
        && (pairVMeter.configuredFor (int (map.hostRate), block.channels) || pairVMeter.configure (int (map.hostRate), block.channels, 300)))
    {
        const auto pairFrames = int (juce::jmin<std::int64_t> (block.frames, end - position));
        const auto samples = size_t (pairFrames * block.channels);
        if (! finiteSamples (block.pcm.data(), samples) || ! finiteSamples (bPcm.data(), samples))
        { board.retire(); pairAMeter.reset(); pairVMeter.reset(); pairATicks.reset(); pairVTicks.reset(); pairKirinExpected = -1; }  // 壊れた値は測らず、窓を新しくする
        else
        {
            if (position != pairKirinExpected) { pairAMeter.reset(); pairVMeter.reset(); pairATicks.reset(); pairVTicks.reset(); }
            pairAMeter.push (block.pcm.data(), pairFrames);
            pairVMeter.push (bPcm.data(), pairFrames);
            pairATicks.push (block.pcm.data(), pairFrames, int (map.hostRate), block.channels);
            pairVTicks.push (bPcm.data(), pairFrames, int (map.hostRate), block.channels);
            // A と V の bin はいつも同じ区切り（片方だけ捨てたら両方とも新しく）。
            const auto a = pairATicks.bins(), v = pairVTicks.bins();
            if ((a == nullptr) != (v == nullptr) || (a && a->size() != v->size())) { pairATicks.reset(); pairVTicks.reset(); }
            pairKirinExpected = position + pairFrames;
            if (board.wanted())
            {
                const auto& stamp = block.boardStamp;
                if (block.boardGain > 0.0f && map.boardGainQualified && boardOwner != 0
                    && block.boardOverflowEpoch == workerBoardOverflowEpoch
                    && stamp.role == map.boardRole && stamp.mapping == map.boardMapping && stamp.sourceStart == position
                    && analysis->current (lease) && boardWanted.load (std::memory_order_acquire)
                    && block.generation == generation.load (std::memory_order_acquire))
                {
                    std::uint32_t gainBits = 0;
                    static_assert (sizeof (gainBits) == sizeof (block.boardGain));
                    std::memcpy (&gainBits, &block.boardGain, sizeof (gainBits));
                    const ReferenceBoardObservation::Proof proof {
                        boardOwner, boardOwner, block.discontinuity, block.generation, stamp.mapping,
                        std::uint64_t (gainBits) + 1, stamp.clock, stamp.role,
                        block.position, block.position + pairFrames, position, position + pairFrames, block.boardGain };
                    board.push (bPcm.data(), pairFrames, proof, block.discontinuity);
                }
                else board.retire(); // No estimate from the UI or replacement PCM.
            }
        }
    }
    else board.retire();
    previousDiscontinuity = block.discontinuity;
    int offset = 0;
    const auto limit = int (juce::jmin<std::int64_t> (block.frames, end - position));
    while (offset < limit)
    {
        const auto at = position + offset;
        auto index = size_t (static_cast<long double> (at) * map.source->audio.sampleRateHz / map.hostRate / timeline.hop);
        while (index + 1 < timeline.bins.size() && timeline.boundary (index + 1) <= at) ++index;
        if (index >= timeline.bins.size()) break;
        const auto start = timeline.boundary (index), finish = juce::jmin (end, timeline.boundary (index + 1));
        const int count = int (juce::jmin<std::int64_t> (limit - offset, finish - at));
        if (count < 1) break;
        if (at == start) { completeBin = true; measuring = true; }
        if (!measuring) { offset += count; continue; }
        const auto pcmOffset = size_t (offset * map.channels), sampleCount = size_t (count * map.channels);
        if (!kirin_reference_visual_push (aMeter, block.pcm.data() + pcmOffset, sampleCount)
            || !kirin_reference_visual_push (bMeter, bPcm.data() + pcmOffset, sampleCount))
        { clearMeters(); return; }
        if (at + count == finish)
        {
            VisualPairBin bin;
            if (kirin_reference_visual_finish (aMeter, &bin.a) && kirin_reference_visual_finish (bMeter, &bin.b)
                && completeBin && bin.a.frames == uint64_t (finish - start) && bin.b.frames == bin.a.frames)
            { bin.pass = timeline.pass; timeline.bins[index] = bin; dirty = true; }
            completeBin = false;
        }
        offset += count;
    }
    expected = position + limit;
}
void VisualObservation::run()
{
    const juce::ScopedNoDenormals noDenormals;  // 無音の端で FFT・フィルタが非正規化数で遅くならない
    std::weak_ptr<const ReferenceAnalysis::Grant> boardLease;
    ReferenceBoardObservation board; // worker owns and drops even when the thread exits while visible
    double nextPublish = 0;
    juce::String readerKey;
    double reopenAfter = 0;
    std::uint64_t workerGeneration = 0;
    double nextRevisionCheck = 0.0; bool sourceUnchanged = false; juce::String checkedKey;
    while (!threadShouldExit())
    {
        bool visible = false; int rate = 0, channels = 0;
        { const juce::ScopedLock lock (controlLock); visible = presented; rate = configuredRate; channels = configuredChannels; }
        runRate = rate; runChannels = channels;
        if (const auto resets = aWindowResets.load (std::memory_order_acquire); resets != aWindowResetsDone)
        {
            aWindowResetsDone = resets; kirinMeter.reset(); targetPeaks->reset(); aSongMeter.clear(); dirty = true;
            // 今の受け口の中身はどれも押す前か押した直後の音。読みがこの位置へ届くまで A の線に入れない。
            aWindowBoundary = writeIndex.load (std::memory_order_acquire);
            aWindowCatchingUp = aWindowBoundary != readIndex.load (std::memory_order_relaxed);
        }
        // サンプルレート・ch 数が替わった（戻っても）：A FROM START を空にする（次の塊を待たない）。
        if (const auto formats = formatChanges.load (std::memory_order_acquire); formats != formatChangesDone)
        { formatChangesDone = formats; aSongMeter.clear(); dirty = true; }
        if (!visible)
        {
            boardWanted.store (false, std::memory_order_release);
            board.retire();
            if (timeline.observing || timeline.pairedObserving)
            { timeline.observing = timeline.pairedObserving = false; dirty = true; clearMeters(); kirinMeter.reset(); targetPeaks->reset(); printMeter.reset(); aSongMeter.interrupt(); }
            refreshWatchMeters (board, false, 0.0);
            if (dirty) publish();
            readIndex.store (writeIndex.load (std::memory_order_acquire), std::memory_order_release);
            aWindowCatchingUp = false;
            // Hidden or closed: do not poll. Any control change that can
            // recreate the observation explicitly wakes this worker.
            wait (-1); continue;
        }
        ReferenceAnalysis::Lease job;
        { const juce::ScopedLock lock(controlLock); job=admission; }
        const auto requestedGeneration=generation.load(std::memory_order_acquire);
        auto next = binding(); // No admission/control lock while consulting the runtime.
        const auto checkedAt = juce::Time::getMillisecondCounterHiRes();
        if (!next.hidden && next.source && (checkedAt >= nextRevisionCheck || checkedKey != next.key))
        {
            RuntimeV2SourceRepository verifier (juce::File {});
            sourceUnchanged = verifier.verifySourceRevision (*next.source).isEmpty();
            checkedKey = next.key; nextRevisionCheck = checkedAt + 100.0;
        }
        next.aligned = next.aligned && sourceUnchanged;
        const bool bindingChanged = timeline.binding.key != next.key
            || timeline.binding.aligned != next.aligned;
        bool wanted = false, pairWanted = false, requestBoard = false;
        {
            const juce::ScopedLock lock (controlLock);
            if(requestedGeneration!=generation.load(std::memory_order_acquire)) { board.retire(); continue; }
            wanted = presented && !paused && rate >= 40000 && rate <= 768000
                && channels >= 1 && channels <= 2;
            pairWanted = wanted && !next.hidden && next.aligned && next.source && next.overview
                && next.overview->waveform && next.hostRate >= 8000 && next.hostRate <= 768000;
            if (! bindingChanged && (std::abs (timeline.binding.gainDb - next.gainDb) > 1.0e-9
                                     || timeline.binding.matched != next.matched))
            {
                // 見せ方（gain・合わせたか）だけが替わった：測ったものは保ち、描く値だけを替える。
                timeline.binding.gainDb = next.gainDb;
                timeline.binding.matched = next.matched;
                dirty = true;
            }
            dirty = dirty || timeline.binding.aDisplayWindowBlocks != next.aDisplayWindowBlocks;  // 今ある分で集計し直す
            if (bindingChanged)
            {
                clearMeters(); timeline.binding = next; timeline.bins.clear(); timeline.hop = 0;
                ++timeline.pass; dirty = true;
                if (next.overview && next.overview->waveform && next.source)
                {
                    timeline.hop = next.overview->waveform->framesPerBin;
                    const auto count = timeline.hop > 0 ? (next.source->audio.totalSampleFrames + timeline.hop - 1) / timeline.hop : 0;
                    if (count > 0 && count <= 2048) timeline.bins.resize (size_t (count));
                }
            }
            else timeline.binding = next;
            pairWanted = pairWanted && !timeline.bins.empty();
            if (!wanted) admission.reset();
            if(!analysis->current(admission)) admission.reset();
            if(wanted && !admission) admission=analysis->acquire();
            const bool observing = wanted && bool(admission);
            dirty = dirty || timeline.observing != observing;
            timeline.observing = observing;
            dirty = dirty || timeline.pairedObserving != (pairWanted && observing);
            timeline.pairedObserving = pairWanted && observing;
            if (accepting.exchange (timeline.observing, std::memory_order_acq_rel) && !timeline.observing)
                generation.fetch_add (1, std::memory_order_acq_rel);
            if (workerGeneration != generation.load (std::memory_order_acquire))
            { clearMeters(); kirinMeter.reset(); targetPeaks->reset(); printMeter.reset(); aSongMeter.interrupt(); ++timeline.pass; dirty = true; workerGeneration = generation.load (std::memory_order_acquire); }
            if (! job) job = admission;
            requestBoard = timeline.observing && !next.hidden && next.source
                && timeline.binding.boardRole != 0 && analysis->current (job);
            // Use the existing visibility/admission serialization. A stale
            // worker iteration cannot restore demand after hide or pause.
            boardWanted.store (requestBoard, std::memory_order_release);
        }
        auto demand = requestBoard ? ReferenceBoardObservation::Demand { workerGeneration, timeline.binding.boardRole, 0, 0 }
                                   : ReferenceBoardObservation::Demand {};
        if (demand.role != timeline.binding.boardRole || !timeline.pairedObserving) demand = {};
        const auto overflow = boardOverflowEpoch.load (std::memory_order_acquire);
        if (bindingChanged || boardLease.owner_before (job) || job.owner_before (boardLease) || overflow != workerBoardOverflowEpoch) board.retire();
        workerBoardOverflowEpoch = overflow; if (requestBoard) boardLease = job; else boardLease.reset();
        board.configure (demand, requestBoard ? job->revision : 0, workerGeneration, rate, channels);
        const auto read = readIndex.load (std::memory_order_relaxed);
        if (read != writeIndex.load (std::memory_order_acquire))
        {
            const auto& block = (*queue)[read];
            const auto epoch = generation.load (std::memory_order_acquire);
            bool decoded = false;
            if (timeline.observing && analysis->current(job) && block.generation == epoch)
            {
                consumeKirin (block, rate);
                if (timeline.pairedObserving)
                {
                    RuntimeV2SourceRepository verifier (juce::File {});
                    const bool sourceAvailable = verifier.verifySourceRevision (*next.source).isEmpty();
                    if (readerKey != next.key)
                    { reader.reset(); readerKey = next.key; reopenAfter = 0; }
                    if (sourceAvailable && !reader && checkedAt >= reopenAfter)
                    {
                        reader = revision_detail::snapshotReader (formats, *next.source);
                        if (!reader) reopenAfter = juce::Time::getMillisecondCounterHiRes() + 150.0;
                    }
                    std::int64_t position = 0;
                    const auto end = VisualTimeline::outputSample (next.source->audio.totalSampleFrames,
                        next.source->audio.sampleRateHz, next.hostRate);
                    if (reader && sourceAvailable && next.mapPosition (block.position, position)
                        && position >= 0 && position < end)
                    {
                        const auto pairedFrames = static_cast<int> (juce::jmin<std::int64_t> (block.frames, end - position));
                        decoded = true;
                        for (int offset = 0; offset < pairedFrames && decoded; offset += 256)
                        {
                            const auto frames = juce::jmin (256, pairedFrames-offset);
                            decoded = readReferenceVisualAudio (*reader, position+offset, frames, int (next.hostRate),
                                next.channels, bAudio, scratch, [this, epoch, &job] (const auto& convert) {
                                    const juce::ScopedLock lock (controlLock);
                                    if (!analysis->current(job) || !presented || paused || epoch != generation.load (std::memory_order_acquire)) return false;
                                    convert(); return true;
                                });
                            if (decoded) for (int c=0; c<next.channels; ++c) for (int i=0; i<frames; ++i)
                                bPcm[size_t ((offset+i)*next.channels+c)] = bAudio.getSample (c,i);
                        }
                        decoded = decoded && verifier.verifySourceRevision (*next.source).isEmpty();
                        // The same selection may have a recoverable reader failure.
                        // Never retry it on every audio block or reuse that failed decoder.
                        if (!decoded && analysis->current(job) && epoch == generation.load (std::memory_order_acquire))
                        { reader.reset(); reopenAfter = juce::Time::getMillisecondCounterHiRes() + 150.0; }
                    }
                }
            }
            if (decoded && analysis->current(job) && block.generation == generation.load (std::memory_order_acquire))
                consumePair (block, board, job);
            else { board.retire(); if (timeline.pairedObserving) clearMeters(); }
            readIndex.store ((read + 1) % queueSize, std::memory_order_release);
            if ((read + 1) % queueSize == aWindowBoundary) aWindowCatchingUp = false;
            KIRIN_REFERENCE_COMMIT_FOR_TEST();
        }
        const auto now = juce::Time::getMillisecondCounterHiRes();
        dirty = dirty || (timeline.binding.songWanted != bool (timeline.aSong)) || (timeline.aSong && aSongMeter.revision() != aSongRevision);
        if (now >= nextPublish)
        {
            refreshWatchMeters (board, requestBoard && boardWanted.load (std::memory_order_acquire), now);
            if (dirty) publish();
            nextPublish = now + 100.0;
        }
        job.reset();
        if (read == writeIndex.load (std::memory_order_acquire)) wait (next.hidden ? 100 : 10);
    }
}
}
