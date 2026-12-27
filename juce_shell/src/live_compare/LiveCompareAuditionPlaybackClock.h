// Included in the realtime callback; no audio, allocation or clock-source change.
    // A host can label its bounce transport as playing, but audition time is not export time.
    const bool auditionPlaying = ! nonRealtimeMode && block.playing;
    const bool enteredOfflineFromAudition = nonRealtimeMode && liveCompare.wasPlaying;
    if (auditionPlaying && frames > 0)
        liveCompare.playedFrames.fetch_add (static_cast<std::uint64_t> (frames), std::memory_order_release);
    if (auditionPlaying && ! liveCompare.wasPlaying)
        liveCompare.playbackRun.fetch_add (1, std::memory_order_acq_rel);
    if (! nonRealtimeMode && ! block.playing)
        liveCompare.contentHold.stopped();
    liveCompare.wasPlaying = auditionPlaying;
