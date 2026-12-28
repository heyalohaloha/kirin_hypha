//! N1862 の合成曲を、製品の engine の受け口（push_samples → 測定の糸 → 常設の
//! メーター）へ通して値を書き出す。合否は読む側で付ける。
use kirin_hypha_ffi::{channel_abi::ChannelLayout, KirinHyphaEngine};
use std::f64::consts::PI;
use std::io::Write;
use std::thread::yield_now;
use std::time::{Duration, Instant};

fn processed(engine: &KirinHyphaEngine) -> Option<(u64, u64)> {
    engine
        .meter_session_v2()
        .ok()
        .map(|v| (v.processed_frames, v.pending_frames))
}

fn wait_until(engine: &KirinHyphaEngine, what: &str, done: impl Fn() -> bool) {
    let start = Instant::now();
    while !done() {
        assert!(start.elapsed() < Duration::from_secs(20), "stall: {what}");
        engine.set_signal_state(1);
        yield_now();
    }
}

#[test]
#[ignore = "54 synthetic three-minute songs through the engine"]
fn n1862_engine_songs() {
    let amps: Vec<Vec<f64>> = include_str!("n1862_amplitudes.tsv")
        .lines()
        .map(|l| {
            l.split('\t')
                .filter(|v| !v.is_empty())
                .map(|v| v.parse().unwrap())
                .collect()
        })
        .collect();
    let only = std::env::var("N1862_RATE").unwrap();
    let mut out = std::fs::File::create(std::env::var("N1862_OUTPUT").unwrap()).unwrap();
    for line in include_str!("n1862_expected.tsv").lines().skip(1) {
        let c: Vec<_> = line.split('\t').collect();
        if c[0] != only {
            continue;
        }
        let fs: u32 = c[0].parse().unwrap();
        let kind: usize = c[1].parse().unwrap();
        let variant = c[3];
        let mut a = amps[kind].clone();
        assert_eq!(a.len(), 180);
        if variant == "head_tail" {
            a[0] = 0.3;
            a[179] = 0.3;
        }
        let engine = KirinHyphaEngine::new(fs, ChannelLayout::stereo());
        engine.set_signal_state(1);
        let f = if kind == 3 { 80. } else { 1000. };
        let mut prev = 0.;
        let mut sent = 0u64;
        for (sec, &amp) in a.iter().enumerate() {
            if variant == "pause_reset" && [30, 60, 90, 120, 150].contains(&sec) {
                assert!(engine.reset_meter_session());
                wait_until(&engine, "reset", || {
                    processed(&engine).is_some_and(|(p, _)| p == 0)
                });
                sent = 0;
                prev = 0.;
            }
            let pcm: Vec<f32> = (0..fs)
                .flat_map(|i| {
                    let t = f64::from(i) / f64::from(fs);
                    let frac = (t / 0.02).min(1.);
                    let env = prev + (amp - prev) * (0.5 - 0.5 * (PI * frac).cos());
                    let tone = 0.7 * (2. * PI * f * t).cos() + 0.3 * (4. * PI * f * t).cos();
                    let right = if kind == 4 {
                        0.2 * (2. * PI * f * t + PI / 3.).cos()
                    } else {
                        tone
                    };
                    [(tone * env) as f32, (right * env) as f32]
                })
                .collect();
            for block in pcm.chunks(fs as usize / 10 * 2) {
                engine.set_signal_state(1);
                engine.push_samples(block, 2);
                sent += block.len() as u64 / 2;
                wait_until(&engine, "drain", || {
                    processed(&engine).is_some_and(|(p, q)| p + q >= sent)
                });
            }
            prev = amp;
        }
        wait_until(&engine, "tail", || {
            processed(&engine).is_some_and(|(p, _)| p == sent)
        });
        wait_until(&engine, "publish", || {
            engine
                .poll_meter_session()
                .is_some_and(|s| s.active_frames == sent)
        });
        let s = engine.poll_meter_session().expect("meter session");
        assert_eq!(engine.overflow_count(), 0);
        let v = |x: Option<f64>| x.map(|x| x.to_string()).unwrap_or_default();
        writeln!(
            out,
            "{fs}\t{kind}\t{variant}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{sent}",
            v(s.summary.lufs_i),
            v(s.maximum.lufs_s),
            v(s.summary.lra),
            v(s.current.psr),
            v(s.song_psr),
            v(s.stereo.correlation),
            v(s.current.lufs_s),
            v(s.plr),
        )
        .unwrap();
    }
}
