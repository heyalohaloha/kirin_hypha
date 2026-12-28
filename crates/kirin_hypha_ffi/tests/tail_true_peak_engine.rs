//! DAW の再生の道で、大きい音のまま切れる終わりの山が、止め方ごとに拾われるかを書き出す。
use kirin_hypha_ffi::{channel_abi::ChannelLayout, KirinHyphaEngine};
use std::f64::consts::PI;
use std::thread::{sleep, yield_now};
use std::time::{Duration, Instant};

const RATE: u32 = 48_000;

fn song() -> Vec<f32> {
    let mut prev = 0.;
    let mut out = Vec::new();
    for amp in [0.05, 0.3] {
        out.extend((0..RATE).flat_map(|i| {
            let t = f64::from(i) / f64::from(RATE);
            let frac = (t / 0.02).min(1.);
            let env = prev + (amp - prev) * (0.5 - 0.5 * (PI * frac).cos());
            let tone = 0.7 * (160. * PI * t).cos() + 0.3 * (320. * PI * t).cos();
            [(tone * env) as f32; 2]
        }));
        prev = amp;
    }
    out
}

fn push(engine: &KirinHyphaEngine, pcm: &[f32], sent: &mut u64) {
    for block in pcm.chunks(RATE as usize / 100 * 2) {
        engine.set_signal_state(1);
        engine.push_samples(block, 2);
        *sent += block.len() as u64 / 2;
        let start = Instant::now();
        while !engine
            .meter_session_v2()
            .is_ok_and(|v| v.processed_frames + v.pending_frames >= *sent)
        {
            assert!(start.elapsed() < Duration::from_secs(20), "stall");
            engine.set_signal_state(1);
            yield_now();
        }
    }
}

/// summary の最大 TP と、止めた時の別の控え（予約欄の f32、旗が立つ時だけ）を書き出す。
fn show(engine: &KirinHyphaEngine, when: &str) {
    let s = engine.poll_meter_session().expect("meter session");
    let v2 = engine.meter_session_v2().ok();
    let stopped = v2.as_ref().and_then(|v| {
        (v.reserved[0] == 1).then(|| f32::from_le_bytes(v.reserved[1..5].try_into().unwrap()))
    });
    println!(
        "TPTAIL\t{when}\tsummary={:?}\tmaximum={:?}\tstopped={stopped:?}\tpending={:?}\t{}",
        s.summary.max_true_peak,
        s.maximum.true_peak,
        v2.map(|v| v.pending_frames),
        s.active_frames
    );
}

#[test]
#[ignore = "prints the true peak after each way of stopping"]
fn tail_true_peak_after_stop() {
    let pcm = song();
    for way in ["one_silent_block", "no_more_blocks", "inactive"] {
        let engine = KirinHyphaEngine::new(RATE, ChannelLayout::stereo());
        let mut sent = 0;
        push(&engine, &pcm, &mut sent);
        sleep(Duration::from_millis(200));
        show(&engine, &format!("{way}:at_end"));
        match way {
            "one_silent_block" => push(&engine, &vec![0.; RATE as usize / 100 * 2], &mut sent),
            "inactive" => engine.set_signal_state(0),
            _ => {}
        }
        sleep(Duration::from_millis(800));
        show(&engine, &format!("{way}:after"));
        if way == "inactive" {
            assert!(engine.reset_meter_session());
            sleep(Duration::from_millis(300));
            show(&engine, "inactive:after_reset");
        }
    }
}
