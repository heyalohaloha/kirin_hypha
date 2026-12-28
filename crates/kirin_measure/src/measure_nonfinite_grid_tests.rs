use super::*;
use crate::record_writer::{drain_record_trace_queue, new_record_trace_queue};

#[test]
fn n1762_tail_drain_physically_consumes_single_bad_sample_without_sliding_trace() {
    const SR: u32 = 48000;
    let tracker = RecordTakeTracker::new();
    tracker.note_capture_window(true, 0, SR as u64);
    tracker.note_capture_window(true, SR as i64, 1);
    tracker.note_capture_window(true, SR as i64 + 1, 4 * SR as u64);
    let frames = 5 * SR as usize + 1;
    let (mut producer, consumer) = rtrb::RingBuffer::new(frames * 2 + 16);
    for i in 0..frames {
        let x = if i == SR as usize {
            f32::NAN
        } else {
            0.25 * (std::f32::consts::TAU * 997. * i as f32 / SR as f32).sin()
        };
        producer.push(x).unwrap();
        producer.push(if x.is_finite() { x } else { 0.0 }).unwrap();
    }
    let mut consumer = MeasureSampleConsumer::watch(consumer);
    let queue = new_record_trace_queue();
    let mut next_trace_ms = 0;
    let mut next_psb_ms = 0;
    let mut trace_resampler = TraceResampler::new(SR, 2).unwrap();
    let mut trace_engine = crate::MeasureEngine::new(SR, ChannelLayout::stereo()).unwrap();
    let mut summary_engine = crate::MeasureEngine::new(SR, ChannelLayout::stereo()).unwrap();
    let summary = std::sync::Arc::new(std::sync::Mutex::new(None));
    let mut chunk = Vec::new();
    let mut phase = crate::phase_d::channels::PhaseDChannelStream::new(
        crate::phase_d::tables::FieldType::Free,
        2,
    );
    let mut phase_slots = Vec::new();
    let mut latest_phase = None;
    let mut core_pending = std::collections::VecDeque::new();
    let mut phase_pending = std::collections::VecDeque::new();
    let mut native_frames = 0;
    let mut consumed_samples = 0;
    let mut last_position_end = None;
    let ok = drain_ring_into_session(
        DrainRingSession {
            consumer: &mut consumer,
            trace_resampler: &mut trace_resampler,
            trace_engine: &mut trace_engine,
            summary_engine: &mut summary_engine,
            session_summary: &summary,
            meter_session: None,
            meter_session_publication: None,
            meter_active: false,
            chunk_f64: &mut chunk,
            phase_d: &mut phase,
            phase_d_slot_pending: &mut phase_slots,
            latest_pd: &mut latest_phase,
            record_core_pending: &mut core_pending,
            record_phase_pending: &mut phase_pending,
            sample_rate: SR,
            n_channels: 2,
            native_frames_total: &mut native_frames,
            consumed_samples: &mut consumed_samples,
            record_take_tracker: &tracker,
            last_capture_position_end: &mut last_position_end,
            finalize_capture: true,
            record_sm: None,
            take_epoch: None,
        },
        Some(RecordTraceDrain {
            queue: &queue,
            timeline: RecordTraceTimeline {
                generation: 1,
                origin_frames_48k: 0,
                origin_native_frames: 0,
                offset_frames_48k: 0,
                offset_native_frames: 0,
                origin_position_samples: Some(0),
            },
            cursor: RecordTraceCursor {
                next_trace_ms: &mut next_trace_ms,
                next_psb_ms: &mut next_psb_ms,
            },
        }),
    );
    assert!(ok);
    assert_eq!(native_frames, frames as u64);
    assert_eq!(consumed_samples, 2 * frames as u64);
    assert!(summary_engine.finalize().lufs_i.is_some());
    let samples = drain_record_trace_queue(&queue);
    // 捕まえる窓は続きの位置なら 1 つにまとまり、読み出しは 100 ms ごと。悪い 1 sample
    // （frame 48000）を 400 ms の窓に含む行（1100〜1400 ms）だけが欠け、前後は測れる。
    for t_ms in (1_000..=1_500).step_by(100) {
        let row = samples.iter().find(|s| s.t_ms == t_ms).expect("trace row");
        assert_eq!(
            row.has_measured_core(),
            !(1_100..=1_400).contains(&t_ms),
            "row at {t_ms} ms"
        );
    }
    for sample in samples
        .iter()
        .filter(|s| s.has_measured_core() && s.t_ms >= 1500)
    {
        assert_eq!(
            sample.position_samples,
            Some((sample.t_ms * SR as u64 / 1000) as i64)
        );
    }
    assert!(samples
        .iter()
        .any(|s| s.t_ms >= 1500 && s.has_measured_core()));
}
