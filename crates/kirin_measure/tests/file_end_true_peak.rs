//! 曲の終わりで終わる区切りだけ、最後の sample の後ろの山を数える（上限の守りに使う値）。
use kirin_measure::analyze_reference_gain;
use kirin_measure::reference_gain::file_end_true_peak;
use std::f64::consts::PI;

const RATE: u32 = 48_000;

/// 大きい音のまま最後まで鳴る 10 秒の曲。
fn song(hz: f64) -> Vec<f32> {
    (0..RATE * 10)
        .flat_map(|i| {
            let t = f64::from(i) / f64::from(RATE);
            let amp = if t > 8. { 0.3 } else { 0.05 + 0.02 * t };
            let v =
                (amp * (0.7 * (2. * PI * hz * t).cos() + 0.3 * (4. * PI * hz * t).cos())) as f32;
            [v; 2]
        })
        .collect()
}

#[test]
fn only_a_section_at_the_end_of_the_song_counts_the_following_peak() {
    let frames = (RATE * 4) as usize * 2;
    for hz in [80.0, 1000.0, 3000.0] {
        let song = song(hz);
        let last = &song[song.len() - frames..];
        // A section cut inside the song stays exactly what it was.
        let middle = &song[frames / 2..frames / 2 + frames];
        for (kind, part) in [("end", last), ("middle", middle)] {
            let plain = analyze_reference_gain(part, part, RATE, 2).unwrap();
            let before = plain.b_cue_true_peak_millidbtp;
            let after = if kind == "end" {
                before.max(file_end_true_peak(part, RATE, 2).unwrap())
            } else {
                before
            };
            println!("BCEND\t{hz}\t{kind}\t{before}\t{after}");
            assert!(after >= before);
            if kind == "end" {
                // The same peak the whole song gives with silence after it.
                let mut whole = song.clone();
                whole.resize(song.len() + 64, 0.0);
                let mut meter = ebur128::EbuR128::new(2, RATE, ebur128::Mode::TRUE_PEAK).unwrap();
                meter.add_frames_f32(&whole).unwrap();
                let truth = 20.0 * meter.true_peak(0).unwrap().log10();
                assert!(
                    (after as f64 / 1000.0 - truth).abs() <= 0.01,
                    "{hz}: {after} {truth}"
                );
            }
        }
    }
}
