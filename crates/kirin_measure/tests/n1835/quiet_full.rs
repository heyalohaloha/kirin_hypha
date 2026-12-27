//! Actual silent_rms numerical subroutine with independent TEST ONLY PCM.
//! No VerifiedTake, no false claims about the three physical captures.
use kirin_measure::measure_harmonics::silent_rms;
use sha2::{Digest, Sha256};
use std::{
    env, fs,
    io::{BufRead, BufReader, Write},
    path::PathBuf,
};
#[test]
#[ignore = "N1835 FULL quiet numerical oracle; host receipt separate"]
fn quiet_full_native() {
    let rate: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let case = env::var("KIRIN_N1835_RECIPE").unwrap();
    let dir = PathBuf::from(env::var_os("KIRIN_N1835_PCM").unwrap());
    let input = env::var_os("KIRIN_N1835_QUIET_FULL").unwrap();
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(out,"rate\tcase\ttake\tchannel\texpected_state\texpected_residual\texpected_bin\tactual_state\tactual_residual\tactual_bin\tstatus").unwrap();
    let mut hashes = Vec::new();
    let mut by_lane = [vec![], vec![]];
    for take in 0..3 {
        let pre = fs::read(dir.join(format!("pre-{take}.f32"))).unwrap();
        let post = fs::read(dir.join(format!("post-{take}.f32"))).unwrap();
        assert_eq!(pre.len(), rate as usize * 8);
        assert_eq!(post.len(), pre.len());
        hashes.push((
            format!("{:x}", Sha256::digest(&pre)),
            format!("{:x}", Sha256::digest(&post)),
        ));
        for lane in 0..2 {
            let a: Vec<f32> = pre
                .as_chunks::<8>()
                .0
                .iter()
                .map(|x| f32::from_le_bytes(x[lane * 4..lane * 4 + 4].try_into().unwrap()))
                .collect();
            let b: Vec<f32> = post
                .as_chunks::<8>()
                .0
                .iter()
                .map(|x| f32::from_le_bytes(x[lane * 4..lane * 4 + 4].try_into().unwrap()))
                .collect();
            let zero = b[rate as usize / 2..].iter().all(|x| *x == 0.);
            let m = silent_rms(&a, &b, rate);
            let state = if m.is_none() {
                "not_measured"
            } else if zero {
                "upper_bound"
            } else {
                "measured"
            };
            by_lane[lane].push((
                state,
                m.map(|v| 20. * v.residual_rms.log10()),
                m.map(|v| 20. * v.bin_rms.log10()),
            ));
        }
    }
    let (mut n, mut bad) = (0, 0);
    for line in BufReader::new(fs::File::open(input).unwrap())
        .lines()
        .skip(1)
    {
        let line = line.unwrap();
        let c: Vec<_> = line.split('\t').collect();
        assert_eq!(c.len(), 9);
        if c[0].parse::<u32>().unwrap() != rate || c[1] != case {
            continue;
        }
        n += 1;
        let lane = usize::from(c[3] == "R");
        let g = &by_lane[lane];
        let (state, x, y) = if c[2] == "aggregate" {
            let mut v: Vec<_> = g.iter().filter_map(|q| q.1).collect();
            v.sort_by(f64::total_cmp);
            if v.len() != 3 || v[2] - v[0] > 1. {
                ("not_measured", None, None)
            } else {
                let st = if g.iter().all(|q| q.0 == "upper_bound") {
                    "upper_bound"
                } else {
                    "measured"
                };
                (
                    st,
                    Some(v[1]),
                    g.iter().filter_map(|q| q.2).max_by(f64::total_cmp),
                )
            }
        } else {
            let take = c[2].parse::<usize>().unwrap() - 1;
            assert_eq!(hashes[take].0, c[7]);
            assert_eq!(hashes[take].1, c[8]);
            g[take]
        };
        let agrees = |expected: &str, value: Option<f64>| {
            let e = expected.parse::<f64>().ok();
            e.zip(value).is_some_and(|(u, v)| (u - v).abs() <= 0.1)
                || e.is_none() && value.is_none()
        };
        let ok = state == c[4] && agrees(c[5], x) && agrees(c[6], y);
        bad += usize::from(!ok);
        writeln!(
            out,
            "{}\t{state}\t{}\t{}\t{}",
            c[..7].join("\t"),
            x.map(|v| v.to_string()).unwrap_or_default(),
            y.map(|v| v.to_string()).unwrap_or_default(),
            if ok { "PASS" } else { "FAIL" }
        )
        .unwrap();
    }
    assert_eq!(n, 8);
    assert_eq!(bad, 0);
}
