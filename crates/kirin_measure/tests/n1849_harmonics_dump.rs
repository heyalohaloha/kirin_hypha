//! N1849-R2 の倍音を全部の組で書き出す（合否は読む側）。入力は 1 周期の f32。
use kirin_measure::measure_offline::harmonics::{
    analyze_captured_tone, analyze_coherent_tone, Harmonics, Level,
};
use std::{fs, io::Write, path::Path};

fn period(path: &Path, frames: usize) -> Vec<f64> {
    let bytes = fs::read(path).unwrap();
    let one: Vec<f64> = bytes
        .as_chunks::<4>()
        .0
        .iter()
        .map(|b| f64::from(f32::from_le_bytes(*b)))
        .collect();
    assert_eq!(frames % one.len(), 0);
    one.iter().copied().cycle().take(frames).collect()
}

fn text(level: Level) -> String {
    match level {
        Level::ObservedDb(db) => db.to_string(),
        Level::BelowFloor => "below".into(),
        Level::OutOfRange => "range".into(),
    }
}

fn write(out: &mut fs::File, key: &str, path: &str, m: &Harmonics) {
    for h in m.harmonics.iter().filter(|h| h.order <= 18) {
        writeln!(out, "{key}\t{path}\t{}\t{}\t", h.order, text(h.post_dbc)).unwrap();
    }
    let limit = m.thd_limit_db.map(|v| v.to_string()).unwrap_or_default();
    writeln!(out, "{key}\t{path}\tTHD\t{}\t{limit}", text(m.thd_db)).unwrap();
}

#[test]
#[ignore = "N1849-R2 fixtures staged by the generator"]
fn n1849_harmonics_all() {
    let base = std::env::var_os("N1849_CASE_DIR").unwrap();
    let base = Path::new(&base);
    let manifest = fs::read_to_string(base.join("manifest.tsv")).unwrap();
    let mut out = fs::File::create(std::env::var_os("N1849_OUTPUT").unwrap()).unwrap();
    for line in manifest.lines().skip(1) {
        let c: Vec<_> = line.split('\t').collect();
        let rate: usize = c[0].parse().unwrap();
        let hz: usize = c[1].parse().unwrap();
        let key = c[..4].join("\t");
        let pre = period(&base.join(c[4]), rate);
        let post = period(&base.join(c[5]), rate);
        for (path, result) in [
            (
                "coherent",
                analyze_coherent_tone(&pre, &post, None, rate as f64, hz),
            ),
            (
                "captured",
                analyze_captured_tone(&pre, &post, None, rate as f64, hz),
            ),
        ] {
            match result {
                Ok(m) => write(&mut out, &key, path, &m),
                Err(e) => writeln!(out, "{key}\t{path}\tERR\t{e:?}\t").unwrap(),
            }
        }
    }
}
