//! The first FREQ pair of a cycle, when both windows say when their audio arrived. However late
//! PRE publishes and however the host rounds its cycle, one pass joins and two never do.
use super::*;
use crate::spectrum_runtime::{SpectrumCycle, SpectrumLapOrigin};

const CADENCE: i64 = 1_600; // 30 frames a second at 48 kHz.
const NS: i64 = 1_000_000_000;

#[derive(Clone, Copy)]
struct Loop {
    /// The two lengths one cycle alternates between (a fractional musical length).
    laps: [i64; 2],
    /// POST hears a position this much after PRE does.
    post_later_ns: i64,
}

impl Loop {
    fn start_of(self, lap: i64) -> i64 {
        (lap / 2) * (self.laps[0] + self.laps[1]) + (lap % 2) * self.laps[0]
    }

    /// The newest complete 4096-sample window after `processed` samples since the first start.
    fn published(self, origin: Uuid, processed: i64, later_ns: i64) -> SpectrumHistory {
        let mut lap = (0..)
            .find(|&lap| self.start_of(lap + 1) > processed)
            .unwrap();
        let whole = |end: i64| end.div_euclid(CADENCE) * CADENCE;
        let mut newest = whole(processed - self.start_of(lap));
        if newest < 4_800 {
            lap -= 1; // The tail stays published until the next pass fills a window.
            newest = whole(self.start_of(lap + 1) - self.start_of(lap));
        }
        let mut history = SpectrumHistory::with_capacity();
        for end in (4_800..=newest)
            .step_by(CADENCE as usize)
            .skip_while(|end| newest - end > 9_600)
        {
            assert!(history.push(frame(end, -12.0 * (lap % 7) as f32)));
        }
        history.set_lap_origin(SpectrumLapOrigin {
            origin,
            lap: lap as u64,
        });
        history.local_cycle = (lap > 0).then(|| SpectrumCycle {
            samples: self.laps[((lap - 1) % 2) as usize] as u64,
            end: self.laps[((lap - 1) % 2) as usize],
        });
        let at = (self.start_of(lap) + newest) * NS / 48_000 + later_ns + 5 * NS;
        history.set_heard_ns(Some(at as u64));
        history
    }
}

fn first_join(case: Loop, phase: i64, pre_lag: i64, post_lag: i64) -> Option<i64> {
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    runtime.observe_legacy_presentation_for_test();
    let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let mut session = coordinator.new_post_session();
    let (post, pre) = (Uuid::new_v4(), Uuid::new_v4());
    let now = Instant::now();
    let mut joined = None;
    for tick in 0..24 {
        let processed = case.start_of(5) + (phase + tick) * CADENCE;
        let local = case.published(post, processed - post_lag * CADENCE, case.post_later_ns);
        let remote = case.published(pre, processed - pre_lag * CADENCE, 0);
        store_joined_spectrum(
            &coordinator,
            &mut session,
            now + Duration::from_millis(34 * tick as u64),
            Some(&local),
            Some(&remote),
        );
        if let Some(difference) = coordinator.try_view().unwrap().difference.as_ref() {
            assert!(
                difference.raw_db.iter().all(|&value| value == 0.0),
                "crossed passes: laps {:?} phase {phase} lag {post_lag}:{pre_lag} tick {tick}",
                case.laps
            );
            joined.get_or_insert(tick);
        }
    }
    coordinator.shutdown();
    runtime.shutdown_and_join();
    joined
}

#[test]
fn a_late_pre_joins_its_own_pass_and_never_the_next_one() {
    for laps in [
        [9_600, 9_600],
        [9_600, 9_601],
        [24_000, 24_000],
        [46_829, 46_830],
    ] {
        for post_later_ns in [0, 3_000_000, 40_000_000] {
            let case = Loop {
                laps,
                post_later_ns,
            };
            for (pre_lag, post_lag) in [(0, 0), (1, 0), (3, 0), (4, 0), (0, 3)] {
                for phase in 0..6 {
                    let joined = first_join(case, phase, pre_lag, post_lag);
                    assert!(
                        joined.is_some(),
                        "never joined: laps {laps:?} phase {phase} lag {post_lag}:{pre_lag}"
                    );
                }
            }
        }
    }
}

#[test]
fn the_moment_survives_the_wire_and_an_older_pre_names_none() {
    let case = Loop {
        laps: [24_000, 24_000],
        post_later_ns: 0,
    };
    let history = case.published(Uuid::new_v4(), 60_000, 0);
    let bytes = codec::encode_snapshot(Uuid::new_v4(), SpectrumClockKind::Presentation, &history);
    let decoded = codec::decode_snapshot(&bytes).unwrap().history;
    assert_eq!(decoded.heard_ns(), history.heard_ns());
    assert!(decoded.heard_ns().is_some());
    let mut old = bytes[..bytes.len() - 8].to_vec();
    old[..8].copy_from_slice(b"KHSPEC07");
    let old = codec::decode_snapshot(&old).unwrap().history;
    assert_eq!(old.heard_ns(), None);
    assert_eq!(old.lap_origin(), history.lap_origin());
}
