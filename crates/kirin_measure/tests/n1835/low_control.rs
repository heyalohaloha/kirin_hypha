use super::distortion::nonlin;
use kirin_measure::{
    measure_auto_inventory::session::Family, measure_low_takes::rows,
    measure_probe_signal::program::low,
};
use std::{
    env, fs,
    io::{BufRead, BufReader, Write},
};
#[test]
#[ignore = "explicit isolated N1835 low-control oracle; no host claims"]
fn low_control_native() {
    let rate: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let input = env::var_os("KIRIN_N1835_LOW_CONTROL_TSV").unwrap();
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(out,"rate\tlevel\trecipe\texpected_reason\texpected\tactual_state\tactual_reason\tactual\terror\tstatus").unwrap();
    let pre = low::build(Family::LowModulation, rate).unwrap().samples;
    let mut count = 0;
    let mut failures = 0;
    for line in BufReader::new(fs::File::open(input).unwrap())
        .lines()
        .skip(1)
    {
        let line = line.unwrap();
        let c: Vec<_> = line.split('\t').collect();
        assert_eq!(c.len(), 7);
        if c[0].parse::<u32>().unwrap() != rate {
            continue;
        }
        let gain = 10f64.powf(c[1].parse::<f64>().unwrap() / 20.);
        let post: Vec<f32> = pre
            .iter()
            .map(|&v| nonlin(c[2], f64::from(v) * gain) as f32)
            .collect();
        let m = rows(Family::LowModulation, &[(&pre[..], &post[..]); 3], rate)
            .pop()
            .unwrap();
        let expected = c[4].parse::<f64>().ok();
        let err = expected.zip(m.value).map(|(a, b)| (a - b).abs());
        let status = if c[3] == "measured" {
            format!("{:?}", m.state) == "Measured" && err.is_some_and(|v| v <= 0.1)
        } else {
            m.value.is_none() && m.basis == c[3]
        };
        count += 1;
        failures += usize::from(!status);
        writeln!(
            out,
            "{}\t{:?}\t{}\t{}\t{}\t{}",
            c[..5].join("\t"),
            m.state,
            m.basis,
            m.value.map(|v| v.to_string()).unwrap_or_default(),
            err.map(|v| v.to_string()).unwrap_or_default(),
            if status { "PASS" } else { "FAIL" }
        )
        .unwrap();
    }
    assert_eq!(count, 36);
    assert_eq!(failures, 0);
}
