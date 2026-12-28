use super::*;

/// Writes the samples handed to Kirin OS. `KIRIN_SPACE_SAMPLES_DIR` receives the files and
/// `KIRIN_SPACE_SAMPLES_WAV` names a stereo 48 kHz PCM programme.
#[test]
#[ignore = "writes sample files for the reader from real programme material"]
fn write_reader_samples() {
    let out = PathBuf::from(std::env::var("KIRIN_SPACE_SAMPLES_DIR").unwrap());
    let wav = std::fs::read(std::env::var("KIRIN_SPACE_SAMPLES_WAV").unwrap()).unwrap();
    let programme = stereo_pcm(&wav);
    let frames = programme.len() / 2;
    let window_at = |frame: usize| programme[2 * frame..2 * (frame + 3_840)].to_vec();
    // Loudest and widest 80 ms of the programme, found by the plain sums.
    let measure = |frame: usize| {
        window_at(frame).chunks(2).fold((0.0, 0.0), |(m, s), p| {
            (
                m + (p[0] + p[1]) * (p[0] + p[1]),
                s + (p[0] - p[1]) * (p[0] - p[1]),
            )
        })
    };
    let starts: Vec<usize> = (0..frames - 3_840).step_by(3_840).collect();
    let by = |score: &dyn Fn((f64, f64)) -> f64| {
        *starts
            .iter()
            .max_by(|a, b| score(measure(**a)).total_cmp(&score(measure(**b))))
            .unwrap()
    };
    let wide = by(&|(_, s)| s);
    let loud = by(&|(m, s)| m + s);
    let half = |ch: usize, keep: [bool; 2]| -> Vec<f64> {
        window_at(ch)
            .chunks(2)
            .flat_map(|p| {
                [
                    if keep[0] { p[0] } else { 0.0 },
                    if keep[1] { p[1] } else { 0.0 },
                ]
            })
            .collect()
    };
    let fading: Vec<f64> = window_at(loud)
        .chunks(2)
        .enumerate()
        .flat_map(|(i, p)| {
            let gain = 0.001 * (1.0 - i as f64 / 3_840.0);
            [p[0] * gain, p[1] * gain]
        })
        .collect();
    let cases: [(&str, Vec<f64>); 7] = [
        ("wide-programme-widest", window_at(wide)),
        ("wide-programme-loudest", window_at(loud)),
        (
            "mono",
            window_at(loud)
                .chunks(2)
                .flat_map(|p| [(p[0] + p[1]) * 0.5; 2])
                .collect(),
        ),
        ("left-only", half(loud, [true, false])),
        ("right-only", half(loud, [false, true])),
        ("uncorrelated-noise", block(|i| [noise(1, i), noise(2, i)])),
        ("just-before-silence", fading),
    ];
    for (name, samples) in cases {
        let mut b = Bench::new();
        b.ask(0);
        b.sync(0);
        b.push(0, &samples);
        b.sync(10);
        let file = out.join(format!("{name}.space.json"));
        std::fs::copy(b.marker.with_extension("space.json"), &file).unwrap();
        println!(
            "{name}: {} bytes, full {}",
            std::fs::metadata(&file).unwrap().len(),
            b.read().unwrap()["space"]["full"]
        );
    }
    println!("programme frames {frames}, widest at {wide}, loudest at {loud}");
}

/// Interleaved stereo of a 16 or 24 bit PCM WAV, only for the sample writer.
fn stereo_pcm(wav: &[u8]) -> Vec<f64> {
    assert_eq!(&wav[..4], b"RIFF");
    let (mut at, mut bits) = (12, 0);
    loop {
        let size = u32::from_le_bytes(wav[at + 4..at + 8].try_into().unwrap()) as usize;
        let body = &wav[at + 8..at + 8 + size];
        match &wav[at..at + 4] {
            b"fmt " => {
                assert_eq!(u16::from_le_bytes([body[2], body[3]]), 2, "stereo");
                assert_eq!(u32::from_le_bytes(body[4..8].try_into().unwrap()), 48_000);
                bits = u16::from_le_bytes([body[14], body[15]]);
            }
            b"data" => {
                let width = usize::from(bits / 8);
                assert!(width == 2 || width == 3);
                return body
                    .chunks_exact(width)
                    .map(|s| {
                        let mut wide = [0_u8; 4];
                        wide[4 - width..].copy_from_slice(s);
                        f64::from(i32::from_le_bytes(wide)) / 2_147_483_648.0
                    })
                    .collect();
            }
            _ => {}
        }
        at += 8 + size + (size & 1);
    }
}
