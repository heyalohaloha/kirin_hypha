use super::*;
use crate::watch_playback_pass::w5::meter_window::W5ActiveSpan;
use crate::{channel_layout::ChannelLayout, CaptureClockSource, MeterClockStart, MeterSession};

const RATE: u32 = 48_000;
const CHUNK: i64 = 4_800;
const TICKET: u64 = 1 << 32;
const OWNER: [u64; 2] = [5, 6];

fn measured_pair(gain: f64) -> (W5Binding, Vec<W5LevelPoint>, (TimeRawPoint, W5MeterWindows)) {
    let binding = W5Binding {
        host_incarnation: [1, 2],
        post_owner: [3, 4],
        pre_owner: OWNER,
        binding_revision: 1,
        claim: 1,
        rate: RATE,
        channels: 2,
        pre_floor: 2,
    };
    let mut pre = MeterSession::new_in_epoch(RATE, ChannelLayout::stereo(), 1).unwrap();
    let mut post = MeterSession::new_in_epoch(RATE, ChannelLayout::stereo(), 2).unwrap();
    let mut pre_tail = Vec::new();
    for block in 0_i64..32 {
        let start = 48_000 + block * CHUNK;
        let mut original = Vec::with_capacity(CHUNK as usize * 2);
        for frame in start..start + CHUNK {
            let t = frame as f64 / f64::from(RATE);
            let sample = (t * 739.0).sin() * (0.21 + 0.07 * (8.0 * t).cos());
            original.extend([sample, -sample]);
        }
        let after: Vec<_> = original.iter().map(|value| value * gain).collect();
        let clock = MeterClockStart {
            playback_start: Some(48_000),
            position_samples: Some(start),
            epoch: Some(1),
            source: CaptureClockSource::ProjectTimeline,
            ..MeterClockStart::default()
        };
        for (session, audio, selected_post) in [
            (&mut pre, original.as_slice(), None),
            (&mut post, after.as_slice(), Some((binding, TICKET))),
        ] {
            let admitted = W5ActiveSpan {
                identity: W5MeterIdentity {
                    pre_owner: OWNER,
                    pre_run: 2,
                    pre_pdc_generation: 0,
                    post_pdc_generation: 0,
                    selected_post,
                    local_ring: 1,
                    local_capture_epoch: 1,
                    local_run: 1,
                    local_clock_revision: 1,
                    local_format_generation: 1,
                    rate: RATE,
                    channels: 2,
                },
                project_start: start,
                pre_processing_start: start + 480,
            };
            assert!(
                session.push_active_at_with_w5(audio, clock, |ledger, frames| {
                    ledger.accept_active(frames, Some(admitted));
                })
            );
        }
        if let Some((raw, windows)) = pre.latest_w5_measurement() {
            pre_tail.push(W5LevelPoint::from_pre(raw.wire, *windows).unwrap());
        }
    }
    (
        binding,
        pre_tail,
        post.latest_w5_measurement().unwrap().clone(),
    )
}

fn peer_wire(point: W5LevelPoint, template: TimeWirePoint) -> TimeWirePoint {
    TimeWirePoint {
        span: point.span,
        run: point.run,
        observed: point.observed,
        endpoint: Some(point.endpoint),
        ..template
    }
}

#[test]
fn w5_level_reader_operates_on_actual_meter_windows_and_separates_previous_lap() {
    for gain in [1.0, 0.5] {
        let (binding, pre, post) = measured_pair(gain);
        let latest = peer_wire(*pre.last().unwrap(), post.0.wire);
        let now = post.0.completed;
        let level = current(&pre, &latest, &post, &post.0, binding, TICKET, now).unwrap();
        let expected = 20.0 * gain.log10();
        for (index, value) in level.values.into_iter().enumerate() {
            let target = if index == 3 { 0.0 } else { expected };
            assert!((value.unwrap() - target).abs() < 0.15);
        }

        let mut with_other_lap = pre.clone();
        let mut older = *pre.last().unwrap();
        older.observed = 1;
        for window in [&mut older.short, &mut older.long].into_iter().flatten() {
            window.processing_begin -= 192_000;
            window.processing_end -= 192_000;
        }
        older.values = [Some(-77.0); 4];
        with_other_lap.insert(0, older);
        assert_eq!(
            current(
                &with_other_lap,
                &latest,
                &post,
                &post.0,
                binding,
                TICKET,
                now
            )
            .unwrap()
            .values,
            level.values
        );

        let mut ambiguous = pre.clone();
        let mut duplicate = *pre.last().unwrap();
        duplicate.observed = 1;
        ambiguous.insert(0, duplicate);
        assert!(current(&ambiguous, &latest, &post, &post.0, binding, TICKET, now).is_none());
        assert!(current(&pre, &latest, &post, &post.0, binding, TICKET + 1, now).is_none());
        assert!(current(
            &pre,
            &latest,
            &post,
            &post.0,
            binding,
            TICKET,
            now + Duration::from_secs(1)
        )
        .is_none());
        let newer_unproved_peer = TimeWirePoint {
            observed: latest.observed + 1,
            ..latest
        };
        assert!(current(
            &pre,
            &newer_unproved_peer,
            &post,
            &post.0,
            binding,
            TICKET,
            now
        )
        .is_none());
    }
}
