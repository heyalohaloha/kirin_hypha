// scripts/measure_truth/match_truth.py と同じ合成の音を、この試験の中で作る。
// DAW も音の再生も使わない。
use kirin_measure::reference_gain::visual::VisualMeter;
use kirin_measure::reference_gain::{analyze_reference_gain, analyze_track_event_gain};
use std::f64::consts::TAU;

/// stereo interleaved の (A, B)。A は B の delta dB。
fn pair(rate: u32, name: &str, delta: f64) -> (Vec<f32>, Vec<f32>) {
    let seconds: u32 = if name == "start3" { 3 } else { 10 };
    let gain = 10_f64.powf(delta / 20.);
    let frames = (rate * seconds) as usize;
    let (mut a, mut b) = (
        Vec::with_capacity(frames * 2),
        Vec::with_capacity(frames * 2),
    );
    for i in 0..frames {
        let t = i as f64 / f64::from(rate);
        let tone = 0.1 * (TAU * 1000. * t).cos();
        let mut wave = tone;
        if name == "sparse" {
            let phase = t % 2.;
            wave *= (phase.min(1.1 - phase) / 0.02).clamp(0., 1.);
        }
        if name == "quiet" {
            wave *= 0.0003;
        }
        if name == "crest" {
            // B だけに短い強い山を置く。
            let x = t - 0.35;
            wave += 0.72 * (-(x / 0.0004).powi(2)).exp() * (TAU * 1000. * x).cos();
        }
        let edge = (t.min(f64::from(seconds) - t) / 0.02).clamp(0., 1.);
        wave *= edge;
        let right = if name == "mono_playback" {
            wave * 0.4
        } else {
            wave
        };
        for channel in [wave, right] {
            let sample = channel as f32;
            b.push(sample);
            a.push(if name == "crest" {
                (tone * edge * gain) as f32
            } else {
                (f64::from(sample) * gain) as f32
            });
        }
    }
    (a, b)
}
#[test]
fn n1751_match_truth() {
    let mut bad = 0;
    for rate in [44100, 48000, 96000] {
        for name in [
            "steady",
            "sparse",
            "quiet",
            "mono_playback",
            "crest",
            "start3",
        ] {
            for delta in [-3.7f64, 3.7] {
                let key = format!("{rate}-{name}-{delta:+.1}");
                let (a, b) = pair(rate, name, delta);
                let measured = analyze_reference_gain(&a, &b, rate, 2);
                let repeat = analyze_reference_gain(&a, &b, rate, 2);
                assert_eq!(
                    measured, repeat,
                    "same PCM and parameters must give same result"
                );
                // 一定の gain なので、鳴っている窓はどれも同じ比になる（crest の B だけの
                // 山は 1 窓で、中央値は動かない）。sparse は音が 1.1 秒ごとに切れ、続きの
                // 3 秒が無いので、全体の合わせは数字を出さず、先頭 4 秒の cue で合わせる。
                let chosen = if name == "sparse" {
                    assert_eq!(
                        measured,
                        Err("reference_gain_paired_blocks_insufficient"),
                        "{key}"
                    );
                    let cue = rate as usize * 4 * 2;
                    analyze_track_event_gain(&a[..cue], &b[..cue], rate, 2)
                        .ok()
                        .map(|x| x.paired_energy_delta_millidb as f64 / 1000.)
                } else {
                    measured
                        .as_ref()
                        .ok()
                        .map(|x| x.paired_loudness_delta_median_millilu as f64 / 1000.)
                };
                let ok = chosen.is_some_and(|v| (v - delta).abs() <= 0.1);
                bad += usize::from(!ok);
                println!(
                    "MATCH\t{key}\t{delta}\t{chosen:?}\t{}",
                    if ok { "PASS" } else { "OUT" }
                );
                // Distinguish full-file integrated from paired median, only APP uses
                // the full qualified EBU gate. Quiet tracks below -70 have no I.
                for (which, x) in [("a", &a), ("b", &b)] {
                    let mut meter = VisualMeter::capture(rate, 2).unwrap();
                    for p in x.chunks(4096 * 2) {
                        assert!(meter.push(p));
                        assert!(meter.finish_bin().is_some());
                    }
                    let (i, tp) = meter.seal_capture();
                    println!("INTEGRATED\t{key}\t{which}\t{i}\t{}", 20. * tp.log10());
                }
            }
        }
    }
    assert_eq!(bad, 0);
}
