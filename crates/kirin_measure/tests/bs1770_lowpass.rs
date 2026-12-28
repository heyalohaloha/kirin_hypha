//! ITU-R BS.1770-6 Annex 1 Attachment 2: above 48 kHz the loudness path drops everything above
//! 24 kHz before the K weighting. Peaks are measured on the original samples.
use ebur128::{loudness_lowpass_coefficients, EbuR128, Mode};

/// Annex 1 Attachment 3, Table 6 (96 kHz), taps 1 to 301.
const TABLE6: &str = include_str!("data/bs1770_6_table6.txt");
const HIGH_RATES: [u32; 4] = [88_200, 96_000, 176_400, 192_000];

fn noise(frames: usize, channels: usize) -> Vec<f64> {
    let mut seed = 0x2545_f491_4f6c_dd1du64;
    (0..frames * channels)
        .map(|_| {
            seed ^= seed << 13;
            seed ^= seed >> 7;
            seed ^= seed << 17;
            (seed >> 11) as f64 / (1u64 << 53) as f64 - 0.5
        })
        .collect()
}

fn tone(rate: u32, hz: f64, peak: f64, frames: usize) -> Vec<f64> {
    (0..frames)
        .flat_map(|n| {
            let v = peak * (2.0 * std::f64::consts::PI * hz * n as f64 / f64::from(rate)).sin();
            [v, v]
        })
        .collect()
}

#[test]
fn the_96_khz_taps_are_table_6() {
    let table: Vec<f64> = TABLE6.lines().map(|v| v.parse().unwrap()).collect();
    let ours = loudness_lowpass_coefficients(96_000);
    assert_eq!(table.len(), 301);
    assert_eq!(ours.len(), 301);
    let worst = table
        .iter()
        .zip(&ours)
        .map(|(a, b)| (a - b).abs())
        .fold(0.0, f64::max);
    assert!(worst <= 1e-9, "{worst}");
}

#[test]
fn every_high_rate_keeps_the_audio_band_and_drops_above_24_khz() {
    for (rate, taps) in [
        (88_200, 277),
        (96_000, 301),
        (176_400, 553),
        (192_000, 601),
        (384_000, 1_201),
    ] {
        let h = loudness_lowpass_coefficients(rate);
        assert_eq!(h.len(), taps, "{rate}");
        for (a, b) in h.iter().zip(h.iter().rev()) {
            assert!((a - b).abs() < 1e-12, "{rate}");
        }
        let gain_db = |hz: f64| {
            let w = 2.0 * std::f64::consts::PI * hz / f64::from(rate);
            let (re, im) = h.iter().enumerate().fold((0.0, 0.0), |(re, im), (n, v)| {
                (re + v * (w * n as f64).cos(), im + v * (w * n as f64).sin())
            });
            20.0 * f64::hypot(re, im).log10()
        };
        for hz in [0.0, 1_000.0, 10_000.0, 20_000.0, 22_000.0] {
            assert!(gain_db(hz).abs() < 0.001, "{rate} {hz} {}", gain_db(hz));
        }
        for hz in [26_000.0, 30_000.0, 40_000.0] {
            assert!(gain_db(hz) < -80.0, "{rate} {hz} {}", gain_db(hz));
        }
    }
}

#[test]
fn rates_up_to_48_khz_have_no_low_pass() {
    for rate in [8_000, 22_050, 32_000, 44_100, 47_999, 48_000] {
        assert!(loudness_lowpass_coefficients(rate).is_empty(), "{rate}");
        let pcm = noise(rate as usize, 2);
        let mut meter = EbuR128::new(2, rate, full_mode()).unwrap();
        feed(&mut meter, &pcm, 512);
        let mut off = EbuR128::new(2, rate, full_mode()).unwrap();
        off.drop_loudness_lowpass();
        feed(&mut off, &pcm, 512);
        assert_eq!(readings(&meter), readings(&off), "{rate}");
    }
    assert!(!loudness_lowpass_coefficients(48_001).is_empty());
}

/// Every reading a meter can give, as bits.
fn readings(meter: &EbuR128) -> Vec<u64> {
    let mut all = vec![
        meter.loudness_momentary().unwrap(),
        meter.loudness_shortterm().unwrap(),
        meter.loudness_global().unwrap(),
        meter.loudness_range().unwrap(),
    ];
    for c in 0..meter.channels() {
        all.push(meter.true_peak(c).unwrap());
        all.push(meter.sample_peak(c).unwrap());
    }
    all.into_iter().map(f64::to_bits).collect()
}

fn full_mode() -> Mode {
    Mode::I | Mode::S | Mode::LRA | Mode::TRUE_PEAK
}

fn feed(meter: &mut EbuR128, pcm: &[f64], frames: usize) {
    for block in pcm.chunks(frames * 2) {
        meter.add_frames_f64(block).unwrap();
    }
}

#[test]
fn block_boundaries_do_not_change_any_bit() {
    for rate in HIGH_RATES {
        let pcm = noise(rate as usize, 2);
        let mut whole = EbuR128::new(2, rate, full_mode()).unwrap();
        whole.add_frames_f64(&pcm).unwrap();
        for frames in [1, 7, 64, 441, 4_096] {
            let mut split = EbuR128::new(2, rate, full_mode()).unwrap();
            feed(&mut split, &pcm, frames);
            assert_eq!(readings(&split), readings(&whole), "{rate} by {frames}");
        }
    }
}

#[test]
fn reset_cut_and_reconfiguration_forget_the_history() {
    let rate = 96_000;
    let loud = noise(rate as usize, 2);
    let next = tone(rate, 1_000.0, 0.01, rate as usize);
    let mut fresh = EbuR128::new(2, rate, full_mode()).unwrap();
    feed(&mut fresh, &next, 4_096);

    let mut reset = EbuR128::new(2, rate, full_mode()).unwrap();
    feed(&mut reset, &loud, 441);
    reset.reset();
    feed(&mut reset, &next, 4_096);
    assert_eq!(readings(&reset), readings(&fresh));

    let mut cut = EbuR128::new(2, rate, full_mode()).unwrap();
    feed(&mut cut, &loud, 441);
    cut.cut_preserving_measurements();
    feed(&mut cut, &next, 4_096);
    assert_eq!(
        cut.loudness_shortterm().unwrap().to_bits(),
        fresh.loudness_shortterm().unwrap().to_bits()
    );

    let mut changed = EbuR128::new(2, 48_000, full_mode()).unwrap();
    feed(&mut changed, &noise(4_800, 2), 480);
    changed.change_parameters(2, rate).unwrap();
    changed.reset();
    feed(&mut changed, &next, 4_096);
    assert_eq!(readings(&changed), readings(&fresh));
}

#[test]
fn seeding_fills_the_low_pass_history_too() {
    let rate = 192_000;
    let pcm = noise(rate as usize * 2, 2);
    // Split on a gating hop, seed the second meter with the whole first part.
    let (head, tail) = pcm.split_at(rate as usize * 2);
    let mut whole = EbuR128::new(2, rate, Mode::M).unwrap();
    feed(&mut whole, head, 512);
    feed(&mut whole, tail, 512);
    let mut seeded = EbuR128::new(2, rate, Mode::M).unwrap();
    seeded.seed_frames_f64(head).unwrap();
    feed(&mut seeded, tail, 512);
    assert!(
        (seeded.loudness_momentary().unwrap() - whole.loudness_momentary().unwrap()).abs() < 1e-9
    );
}

#[test]
fn peaks_never_pass_the_low_pass_and_ultrasonics_leave_loudness() {
    for rate in HIGH_RATES {
        let pcm = tone(rate, 30_000.0, 0.5, rate as usize);
        let mut meter = EbuR128::new(2, rate, full_mode()).unwrap();
        let mut plain = EbuR128::new(2, rate, full_mode()).unwrap();
        plain.drop_loudness_lowpass();
        feed(&mut meter, &pcm, 1_024);
        feed(&mut plain, &pcm, 1_024);
        for c in 0..2 {
            assert_eq!(
                meter.true_peak(c).unwrap().to_bits(),
                plain.true_peak(c).unwrap().to_bits()
            );
            assert_eq!(
                meter.sample_peak(c).unwrap().to_bits(),
                plain.sample_peak(c).unwrap().to_bits()
            );
        }
        let (cut, uncut) = (
            meter.loudness_momentary().unwrap(),
            plain.loudness_momentary().unwrap(),
        );
        assert!(uncut > -10.0, "{rate}: {uncut}");
        assert!(cut < -80.0, "{rate}: {cut}");
    }
}

/// The filter delays the loudness path by order / 2 frames (about 1.56 ms). Only the first
/// window of a stream sees it: that many frames of it are still empty.
#[test]
fn the_delay_shows_only_in_the_first_window() {
    for rate in HIGH_RATES {
        let delay = (loudness_lowpass_coefficients(rate).len() - 1) / 2;
        let pcm = tone(rate, 1_000.0, 0.1, rate as usize * 2);
        let frames = rate as usize / 10;
        let mut meter = EbuR128::new(2, rate, full_mode()).unwrap();
        let mut momentary = Vec::new();
        for block in pcm.chunks(frames * 2) {
            meter.add_frames_f64(block).unwrap();
            momentary.push(meter.loudness_momentary().unwrap());
        }
        let steady = momentary[15];
        let missing = 10.0 * (1.0 - delay as f64 / (4 * frames) as f64).log10();
        assert!(
            (momentary[3] - steady - missing).abs() < 0.002,
            "{rate}: {} {missing}",
            momentary[3] - steady
        );
        assert!((momentary[4] - steady).abs() < 0.000_1, "{rate}");
    }
}

#[test]
fn the_kirin_os_formula_also_leaves_the_low_pass_out() {
    let rate = 96_000;
    let pcm = tone(rate, 30_000.0, 0.5, rate as usize);
    let mut meter = EbuR128::new(2, rate, full_mode()).unwrap();
    meter.use_kirin_os_hop_formula();
    feed(&mut meter, &pcm, 1_024);
    assert!(meter.loudness_momentary().unwrap() > -10.0);
    meter.change_parameters(2, 192_000).unwrap();
    feed(&mut meter, &tone(192_000, 30_000.0, 0.5, 192_000), 1_024);
    assert!(meter.loudness_momentary().unwrap() > -10.0);
}

/// Cost of one second of stereo audio in 512-frame blocks, without and with the low-pass.
/// `cargo test --release -- --ignored --nocapture cost_of_one_second`
#[test]
#[ignore]
fn cost_of_one_second() {
    for rate in [96_000u32, 192_000] {
        let pcm = noise(rate as usize, 2);
        for (name, mode) in [("loudness", Mode::I | Mode::S), ("full", full_mode())] {
            for low_pass in [false, true] {
                let mut times: Vec<_> = (0..5)
                    .map(|_| {
                        let mut meter = EbuR128::new(2, rate, mode).unwrap();
                        if !low_pass {
                            meter.drop_loudness_lowpass();
                        }
                        let started = std::time::Instant::now();
                        for _ in 0..5 {
                            feed(&mut meter, &pcm, 512);
                        }
                        std::hint::black_box(meter.loudness_momentary().unwrap());
                        started.elapsed().as_secs_f64() / 5.0 * 1_000.0
                    })
                    .collect();
                times.sort_by(f64::total_cmp);
                println!(
                    "COST\t{rate}\t{name}\tlow_pass={low_pass}\t{:.3} ms per s",
                    times[2]
                );
            }
        }
    }
}
