#[cfg(test)]
mod admission_contract_tests {
    use super::{ChannelLayout, KirinHyphaEngine, RecordTakeBlock, MAX_AUDIO_BLOCK_FRAMES};
    use kirin_measure::{
        AuxiliaryClockSamples, AuxiliaryClockSource, CaptureClockSource,
        PresentationLatencySamples, PresentationLatencySource,
    };

    #[test]
    fn shipping_transaction_rejects_channel_remainder_without_advancing_clock() {
        let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
        assert!(!engine.push_samples_transaction(&[0.0, 1.0, 2.0], 2));
        assert_eq!(engine.overflow_count(), 3);
        assert_eq!(engine.record_take_tracker.captured_frames_total(), 0);
    }

    #[test]
    fn shipping_transaction_reports_success_only_after_audio_and_clock_commit() {
        let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
        engine.note_capture_window(
            true,
            42,
            1,
            kirin_measure::CaptureClockSource::ProjectTimeline,
        );
        assert!(engine.push_samples_transaction(&[0.25, -0.25], 2));
        assert_eq!(engine.record_take_tracker.captured_frames_total(), 1);

        assert!(!engine.push_samples_transaction(&[0.0, 0.0], 2));
        assert_eq!(engine.record_take_tracker.captured_frames_total(), 1);
    }

    #[test]
    fn shipping_transaction_commits_auxiliary_clock_and_pdc_with_the_same_audio() {
        let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
        engine.note_capture_window_with_clocks(
            true,
            20_000,
            2,
            CaptureClockSource::ProjectTimeline,
            PresentationLatencySamples {
                source: PresentationLatencySource::Vst3,
                input: Some(0),
                output: Some(4_096),
            },
            AuxiliaryClockSamples {
                source: AuxiliaryClockSource::Vst3Continuous,
                samples: Some(20_000),
            },
            false,
        );
        let staged = engine
            .take_pending_capture_window(2)
            .expect("one coherent staged descriptor");
        assert_eq!(staged.auxiliary.samples, Some(20_000));
        assert_eq!(
            staged.auxiliary.source,
            AuxiliaryClockSource::Vst3Continuous
        );
        assert_eq!(
            staged.presentation_latency.source,
            PresentationLatencySource::Vst3
        );
        assert_eq!(staged.presentation_latency.output, Some(4_096));
        engine.note_capture_window_with_clocks(
            true,
            20_000,
            2,
            CaptureClockSource::ProjectTimeline,
            staged.presentation_latency,
            staged.auxiliary,
            false,
        );
        assert!(engine.push_samples_transaction(&[0.25, -0.25, 0.5, -0.5], 2));
        assert_eq!(engine.record_take_tracker.captured_frames_total(), 2);
    }

    #[test]
    fn shipping_transaction_rejects_nonempty_unclocked_watch_and_record() {
        let watch = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
        assert!(!watch.push_samples_transaction(&[0.0, 0.0], 2));
        assert_eq!(watch.overflow_count(), 2);
        assert_eq!(watch.record_take_tracker.captured_frames_total(), 0);

        let record = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
        record.set_license(super::LICENSE_OS);
        assert!(record.enter_record());
        record.stage_record_block(RecordTakeBlock {
            generation: 0,
            recording: true,
            rendered: true,
            playing: true,
            offline: true,
            position_valid: true,
            position_samples: 0,
            num_frames: 1,
            clock_start_samples: 0,
            clock_end_samples: None,
        });
        assert!(!record.push_samples_transaction(&[0.0, 0.0], 2));
        assert_eq!(record.overflow_count(), 2);
        assert_eq!(record.record_take_tracker.captured_frames_total(), 0);
        assert_eq!(record.record_sm.record_started_at_position_samples(), None);
    }

    #[test]
    fn shipping_transaction_rejects_frames_above_declared_host_maximum() {
        let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
        let frames = MAX_AUDIO_BLOCK_FRAMES + 1;
        let block = vec![0.0; frames * 2];
        engine.note_capture_window(
            true,
            0,
            frames as u64,
            kirin_measure::CaptureClockSource::ProjectTimeline,
        );
        assert!(!engine.push_samples_transaction(&block, 2));
        assert_eq!(engine.overflow_count(), block.len() as u64);
        assert_eq!(engine.record_take_tracker.captured_frames_total(), 0);
    }
}
