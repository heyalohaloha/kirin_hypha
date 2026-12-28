//! N1830 の HarmonicsOS の行を製品の入口 analyze_captured_tone で照らす（許差は歪みの段と同じ 0.1 dB）。
use kirin_measure::measure_offline::harmonics::{analyze_captured_tone, Level};
use std::{
    env, fs,
    io::{BufRead, BufReader, Write},
    path::PathBuf,
};

#[test]
#[ignore = "N1830 HarmonicsOS rows, one rate partition"]
fn harmonics_os_native() {
    let rate: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let dir = PathBuf::from(env::var_os("KIRIN_N1835_PCM").unwrap());
    let path = env::var_os("KIRIN_N1835_DISTORTION_TSV").unwrap();
    let read = |name: String| -> Vec<f64> {
        fs::read(dir.join(name))
            .unwrap()
            .as_chunks::<4>()
            .0
            .iter()
            .map(|b| f64::from(f32::from_le_bytes(*b)))
            .collect()
    };
    let bin = (1000. * 65536. / f64::from(rate)).round() as usize;
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(
        out,
        "rate\tlevel\toversample\torder\texpected\tactual\tproduct_state\tstatus"
    )
    .unwrap();
    let (mut rows, mut bad) = (0, 0);
    for line in BufReader::new(fs::File::open(path).unwrap())
        .lines()
        .skip(1)
    {
        let line = line.unwrap();
        let c: Vec<_> = line.split('\t').collect();
        if c[0].parse::<u32>().unwrap() != rate || c[4] != "HarmonicsOS" {
            continue;
        }
        rows += 1;
        let pre = read(format!("{rate}-{}-pre.f32", c[1]));
        let post = read(format!("{rate}-{}-os{}.f32", c[1], c[3]));
        let order: usize = c[6].parse().unwrap();
        let found = analyze_captured_tone(&pre, &post, None, f64::from(rate), bin)
            .ok()
            .and_then(|h| {
                h.harmonics
                    .iter()
                    .find(|q| q.order == order)
                    .map(|q| q.post_dbc)
            });
        let actual = match found {
            Some(Level::ObservedDb(v)) => Some(v),
            _ => None,
        };
        let expected = c[9].parse::<f64>().ok();
        let ok = match (expected, actual) {
            (Some(e), Some(a)) => (e - a).abs() <= 0.1,
            (None, None) => true,
            _ => false,
        };
        bad += usize::from(!ok);
        writeln!(
            out,
            "{rate}\t{}\t{}\t{order}\t{}\t{}\t{found:?}\t{}",
            c[1],
            c[3],
            c[9],
            actual.map(|v| v.to_string()).unwrap_or_default(),
            if ok { "PASS" } else { "FAIL" }
        )
        .unwrap();
    }
    assert_eq!(rows, 54);
    out.flush().unwrap();
    println!("HarmonicsOS rows={rows} failures={bad}");
}
