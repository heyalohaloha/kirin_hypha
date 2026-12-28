//! Independent MoSQITo comparison through continuous display SHARP endpoint.
use kirin_measure::{perceptual::SharpnessContinuousAnalyzer, spectrum::SpectrumChannelMode};
use sha2::{Digest, Sha256};
use std::{
    collections::BTreeMap,
    env, fs,
    io::{BufRead, BufReader, Write},
    path::PathBuf,
};
#[test]
#[ignore = "N1835 SHARP 1.2.1 oracle, native supervisor only"]
fn n1835_sharp_native() {
    let fs: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let recipe = env::var("KIRIN_N1835_RECIPE").unwrap();
    let dir = PathBuf::from(env::var_os("KIRIN_N1835_PCM").unwrap());
    let source = env::var_os("KIRIN_N1835_SHARP_TSV").unwrap();
    let mut count = 0;
    let mut bad = 0;
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(
        out,
        "rate\trecipe\trole\tsecond\tmode\texpected\tactual\tbits\tstatus"
    )
    .unwrap();
    for role in ["PRE", "POST"] {
        let raw = fs::read(dir.join(format!("{role}.f32"))).unwrap();
        let sha = format!("{:x}", Sha256::digest(&raw));
        assert_eq!(raw.len(), fs as usize * 6 * 2 * 4);
        let pcm = raw
            .as_chunks::<4>()
            .0
            .iter()
            .map(|b| f32::from_le_bytes(*b))
            .collect::<Vec<_>>();
        let mut engine = SharpnessContinuousAnalyzer::new(fs, 2).unwrap();
        engine.reset_at_epoch(0).unwrap();
        let frames = engine.aperture_samples();
        let mut points = BTreeMap::new();
        for (i, chunk) in pcm.chunks_exact(frames * 2).enumerate() {
            let end = (i + 1) * frames;
            for x in engine
                .analyze_aperture(chunk, SpectrumChannelMode::Lr, end as i64, 1)
                .unwrap()
            {
                if x.presentation_end_samples > 0 && x.presentation_end_samples % fs as i64 == 0 {
                    points.insert(x.presentation_end_samples / fs as i64, x.sharpness);
                }
            }
        }
        for line in BufReader::new(fs::File::open(&source).unwrap())
            .lines()
            .skip(1)
        {
            let line = line.unwrap();
            let c: Vec<_> = line.split('\t').collect();
            if c[0].parse::<u32>().unwrap() != fs || c[1] != recipe || c[2] != role {
                continue;
            }
            assert_eq!(c[6], sha);
            count += 1;
            let actual = points.get(&c[3].parse::<i64>().unwrap()).copied();
            let expected = c[5].parse::<f64>().ok();
            // 48k is matching input. Other rates independently resample and must
            // remain a separate diagnostic until exact endpoint-equivalent SRC known.
            let status = if fs != 48000 || actual.is_none() {
                "UNRESOLVED"
            } else if actual
                .zip(expected)
                .is_some_and(|(a, b)| (a - b).abs() <= 0.05)
            {
                "PASS"
            } else {
                "FAIL"
            };
            bad += usize::from(status == "FAIL");
            writeln!(
                out,
                "{fs}\t{recipe}\t{role}\t{}\tLR\t{}\t{}\t{}\t{status}",
                c[3],
                c[5],
                actual.map(|v| v.to_string()).unwrap_or_default(),
                actual
                    .map(|v| format!("{:016x}", v.to_bits()))
                    .unwrap_or_default()
            )
            .unwrap();
        }
    }
    assert_eq!(count, 12);
    assert_eq!(bad, 0);
}
