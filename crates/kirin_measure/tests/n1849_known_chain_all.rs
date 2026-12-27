//! N1849 の Gain/Static を全部の組で流し、最初の外れで止めずに製品の値を書き出す。
//! 入力は 1 周期の f32（PRE/POST）で、ここで 1 秒へ並べる。合否は読む側で付ける。
use kirin_measure::measure_offline::harmonics::analyze_coherent_tone;
use std::{fs, io::Write, path::Path};

fn period(path: &Path, frames: usize) -> Vec<f64> {
    let bytes = fs::read(path).unwrap();
    assert_eq!(bytes.len() % 4, 0);
    let one: Vec<f64> = bytes
        .as_chunks::<4>()
        .0
        .iter()
        .map(|b| f64::from(f32::from_le_bytes(*b)))
        .collect();
    assert_eq!(frames % one.len(), 0);
    one.iter().copied().cycle().take(frames).collect()
}

#[test]
#[ignore = "N1849 coherent fixtures staged by the generator"]
fn n1849_all_cases() {
    let base = std::env::var_os("N1849_CASE_DIR").unwrap();
    let base = Path::new(&base);
    let manifest = fs::read_to_string(base.join("manifest.tsv")).unwrap();
    let mut out = fs::File::create(std::env::var_os("N1849_OUTPUT").unwrap()).unwrap();
    for line in manifest.lines().skip(1) {
        let c: Vec<_> = line.split('\t').collect();
        let rate: usize = c[0].parse().unwrap();
        let hz: usize = c[1].parse().unwrap();
        let pre = period(&base.join(c[4]), rate);
        let post = period(&base.join(c[5]), rate);
        let actual = analyze_coherent_tone(&pre, &post, None, rate as f64, hz)
            .map(|q| (q.post_fundamental_dbfs - q.pre_fundamental_dbfs).to_string());
        writeln!(
            out,
            "{line}\t{}",
            actual.unwrap_or_else(|e| format!("Err({e:?})"))
        )
        .unwrap();
    }
}
