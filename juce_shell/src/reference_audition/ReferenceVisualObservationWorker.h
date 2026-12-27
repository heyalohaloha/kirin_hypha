// Included by ReferenceVisualObservation.cpp: Visual observation worker with unchanged compiled function.
void VisualObservation::run()
{ ::hypha::nameThisThread ("hypha-ref-view");
    const juce::ScopedNoDenormals noDenormals;  // 無音の端で FFT・フィルタが非正規化数で遅くならない
    std::weak_ptr<const ReferenceAnalysis::Grant> boardLease;
    ReferenceBoardObservation board; // worker owns and drops even when the thread exits while visible
    double nextPublish = 0;
    juce::String readerKey;
    double reopenAfter = 0;
    high_quality_src::PhaseTable conversionPhases;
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
                                     || timeline.binding.matched != next.matched || timeline.binding.matchLimited != next.matchLimited))
            {
                // 見せ方（gain・合わせたか）だけが替わった：測ったものは保ち、描く値だけを替える。
                timeline.binding.gainDb = next.gainDb;
                timeline.binding.matched = next.matched;
                timeline.binding.matchLimited = next.matchLimited;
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
                    const auto count = timeline.hop > 0 ? (next.source->effectiveSampleFrames() + timeline.hop - 1) / timeline.hop : 0;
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
                    const auto end = VisualTimeline::outputSample (next.source->effectiveSampleFrames(),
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
                                }, &conversionPhases);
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
