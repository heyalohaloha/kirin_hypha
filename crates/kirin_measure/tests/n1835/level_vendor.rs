//! Fixed-coefficient product comparison; ideal 8x is a separately retained oracle.
use super::level::actual;
use sha2::{Digest, Sha256};
use std::{
    env, fs,
    io::{BufRead, BufReader, Write},
    path::PathBuf,
};
#[test]
#[ignore = "N1835 product-matched vendor TP, MAX, PLR, floor; supervisor only"]
fn n1835_level_vendor_native() {
    let rate: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let recipe = env::var("KIRIN_N1835_RECIPE").unwrap();
    let block: usize = env::var("KIRIN_N1835_BLOCK").unwrap().parse().unwrap();
    let contract = env::var("KIRIN_N1835_PSR_CONTRACT").unwrap();
    assert!(["fixed400", "contract3s"].contains(&contract.as_str()));
    let dir = PathBuf::from(env::var_os("KIRIN_N1835_PCM").unwrap());
    let source = env::var_os("KIRIN_N1835_LEVEL_VENDOR_TSV").unwrap();
    let mut count = 0;
    let mut bad = 0;
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(
        out,
        "rate\trecipe\trole\tsecond\tmetric\texpected\tactual\tbits\tstatus"
    )
    .unwrap();
    for role in ["PRE", "POST"] {
        let raw = fs::read(dir.join(format!("{role}.f32"))).unwrap();
        let sha = format!("{:x}", Sha256::digest(&raw));
        assert_eq!(raw.len(), rate as usize * 6 * 2 * 4);
        let pcm = raw
            .as_chunks::<4>()
            .0
            .iter()
            .map(|b| f64::from(f32::from_le_bytes(*b)))
            .collect::<Vec<_>>();
        let values = actual(rate, block, &pcm);
        for line in BufReader::new(fs::File::open(&source).unwrap())
            .lines()
            .skip(1)
        {
            let line = line.unwrap();
            let c: Vec<_> = line.split('\t').collect();
            assert_eq!(c.len(), 8);
            if c[0].parse::<u32>().unwrap() != rate || c[1] != recipe || c[2] != role {
                continue;
            }
            assert_eq!(c[7], sha);
            assert_eq!(c[6], "4");
            count += 1;
            let second: usize = c[3].parse().unwrap();
            let metric = c[4];
            let selected = match metric {
                "PSR_FIXED400" => contract == "fixed400",
                "PSR_CONTRACT3S" => contract == "contract3s",
                _ => true,
            };
            let source_key = if metric.starts_with("PSR_") {
                "PSR"
            } else {
                metric
            };
            let val = values[&second].get(source_key).copied().flatten();
            let expected = c[5].parse::<f64>().ok();
            let tol = if matches!(metric, "TP" | "MAX_TP") {
                0.01
            } else {
                0.1
            };
            let ok = val.zip(expected).is_some_and(|(a, b)| (a - b).abs() <= tol)
                || val.is_none() && expected.is_none();
            let status = if !selected {
                "DIAGNOSTIC_OTHER_CONTRACT"
            } else if ok {
                "PASS"
            } else {
                "FAIL"
            };
            bad += usize::from(status == "FAIL");
            writeln!(
                out,
                "{rate}\t{recipe}\t{role}\t{second}\t{metric}\t{}\t{}\t{}\t{status}",
                c[5],
                val.map(|v| v.to_string()).unwrap_or_default(),
                val.map(|v| format!("{:016x}", v.to_bits()))
                    .unwrap_or_default()
            )
            .unwrap();
        }
    }
    assert_eq!(count, 108);
    assert_eq!(bad, 0);
}
