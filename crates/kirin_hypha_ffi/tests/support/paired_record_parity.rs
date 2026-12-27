//! Record-only fixtures. The candidate list needs just the shared worker waits.
#[path = "paired_record.rs"]
mod common;
pub use common::{service_until, wait_for_admitted_audio};
use kirin_hypha_ffi::KirinHyphaEngine;

pub fn wait_for_closed_writers(pre: &KirinHyphaEngine, post: &KirinHyphaEngine) {
    service_until(pre, post, || !post.is_recording() && !pre.is_recording());
    service_until(pre, post, || {
        [pre, post].into_iter().all(|engine| {
            engine.poll_record_display().is_some_and(|snapshot| {
                matches!(
                    snapshot.status,
                    kirin_measure::RecordDisplayStatus::Finalized
                        | kirin_measure::RecordDisplayStatus::Unavailable
                        | kirin_measure::RecordDisplayStatus::Dismissed
                )
            })
        })
    });
}

use kirin_measure::record_take::{
    CaptureClockSource, PresentationLatencySamples, PresentationLatencySource, RecordTakeBlock,
};

pub fn push_positioned_stereo(engine: &KirinHyphaEngine, samples: &[f32], position_samples: i64) {
    let num_frames = (samples.len() / 2) as u64;
    let recording = engine.is_recording();
    engine.note_record_block(RecordTakeBlock {
        generation: 0,
        recording,
        rendered: recording,
        playing: true,
        offline: false,
        position_valid: true,
        position_samples,
        num_frames,
        clock_start_samples: 0,
        clock_end_samples: None,
    });
    engine.note_capture_window_with_presentation(
        true,
        position_samples,
        num_frames,
        CaptureClockSource::ProjectTimeline,
        PresentationLatencySamples {
            source: PresentationLatencySource::Vst3,
            input: Some(0),
            output: Some(0),
        },
        false,
    );
    engine.push_samples(samples, 2);
}
