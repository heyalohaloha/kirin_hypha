use kirin_hypha_ffi::KirinHyphaEngine;
use kirin_measure::{channel_layout::ChannelLayout, identity_refcount};
use std::thread::sleep;
use std::time::{Duration, Instant};

fn feed_measurement(engine: &KirinHyphaEngine, rate: u32) -> Option<f64> {
    let mut phase = 0;
    engine.set_signal_state(1);
    let start = Instant::now();
    let mut first_sequence = None;
    for block in 1..=20 {
        let chunk: Vec<f32> = (0..rate / 10)
            .flat_map(|_| {
                let sample = ((phase as f64) * std::f64::consts::TAU * 1000.0 / f64::from(rate))
                    .sin() as f32
                    * 0.1;
                phase += 1;
                [sample, sample]
            })
            .collect();
        engine.push_samples(&chunk, 2);
        // Follow the audio timeline. A late callback has no sleep debt.
        let due = start + Duration::from_millis(block * 100);
        if let Some(remaining) = due.checked_duration_since(Instant::now()) {
            sleep(remaining);
        }
        if let Some(result) = engine.poll_result() {
            // The second run must not pass on a snapshot from before retirement.
            let initial = *first_sequence.get_or_insert(result.measure_sequence);
            if block >= 12 && result.measure_sequence != initial {
                if let Some(value) = result.lufs_m.filter(|value| value.is_finite()) {
                    engine.push_samples(&[], 2);
                    return Some(value);
                }
            }
        }
    }
    None
}

#[test]
#[ignore = "starts local measure workers; run in the existing isolated engine lane"]
fn timer_replacement_measures_before_retiring_the_unpublished_old_watch_engine() {
    let base = identity_refcount();
    let old = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
    let new = KirinHyphaEngine::new(96_000, ChannelLayout::stereo());
    assert_eq!(identity_refcount(), base + 2);
    let old_pair = old.pair_status();
    let new_pair = new.pair_status();
    // Model the ownership boundary, not a DAW or a previously recorded artifact.
    let control = feed_measurement(&new, 96_000).expect("new Watch engine must already measure");
    assert_eq!(old.pair_status(), old_pair);
    assert_eq!(new.pair_status(), new_pair);
    assert!(!old.is_recording() && !new.is_recording());
    drop(old);
    assert_eq!(identity_refcount(), base + 1);
    assert_eq!(new.pair_status(), new_pair);
    assert!(!new.is_recording());
    let after =
        feed_measurement(&new, 96_000).expect("old retirement must not end the new measure");
    assert!((after - control).abs() <= 0.1, "{after} vs {control}");
    drop(new);
    assert_eq!(identity_refcount(), base);
}
