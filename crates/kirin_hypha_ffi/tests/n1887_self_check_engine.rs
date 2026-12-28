//! N1887 の確認用の WAV を製品の engine の受け口へ通し、画面の元になる値を書き出す。
//! WAV は `node scripts/make_check_signals.mjs DIR` で作り、DIR を KIRIN_N1887_WAVS で渡す。
use kirin_hypha_ffi::{channel_abi::ChannelLayout, KirinHyphaEngine};
use std::thread::{sleep, yield_now};
use std::time::{Duration, Instant};

#[test]
#[ignore = "needs the generated check signals"]
fn n1887_self_check_engine() {
    let dir = std::path::PathBuf::from(std::env::var("KIRIN_N1887_WAVS").unwrap());
    let mut names: Vec<_> = std::fs::read_dir(&dir)
        .unwrap()
        .map(|e| e.unwrap().path())
        .filter(|p| p.extension().is_some_and(|x| x == "wav"))
        .collect();
    names.sort();
    for path in names {
        let pcm: Vec<f32> = std::fs::read(&path).unwrap()[44..]
            .as_chunks::<3>()
            .0
            .iter()
            .map(|b| (i32::from_le_bytes([0, b[0], b[1], b[2]]) >> 8) as f32 / 8_388_608.0)
            .collect();
        let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
        let mut sent = 0u64;
        for block in pcm.chunks(4_800 * 2) {
            engine.set_signal_state(1);
            engine.push_samples(block, 2);
            sent += block.len() as u64 / 2;
            let start = Instant::now();
            while !engine
                .meter_session_v2()
                .is_ok_and(|v| v.processed_frames + v.pending_frames >= sent)
            {
                assert!(start.elapsed() < Duration::from_secs(20), "stall");
                engine.set_signal_state(1);
                yield_now();
            }
        }
        sleep(Duration::from_millis(300));
        let s = engine.poll_meter_session().expect("meter session");
        assert_eq!(engine.overflow_count(), 0);
        let name = path.file_name().unwrap().to_string_lossy();
        println!(
            "N1887\t{name}\tI={:?}\tM={:?}\tS={:?}\tTP={:?}\tLRA={:?}\tPSR={:?}\tsongPSR={:?}\tPLR={:?}\tcorr={:?}",
            s.summary.lufs_i,
            s.current.lufs_m,
            s.current.lufs_s,
            s.summary.max_true_peak,
            s.summary.lra,
            s.current.psr,
            s.song_psr,
            s.plr,
            s.stereo.correlation,
        );
        println!("N1887CUR\t{name}\t{:?}", s.current);
    }
}
