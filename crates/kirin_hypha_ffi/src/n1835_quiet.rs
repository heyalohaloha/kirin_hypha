//! Synthetic separate PRE and POST quiet receipt adapter. No audio routing.
use super::noise::QuietInput;
use kirin_measure::{
    measure_probe_gate::{BlockEvidence, HostFormat, ProbeRenderClock, Route, Transport, Wrapper},
    measure_probe_response::QuietFloor,
    CaptureClockSource,
};
use std::{
    env, fs,
    io::{BufRead, BufReader, Write},
    path::PathBuf,
};
#[path = "../../kirin_measure/tests/n1835/noise.rs"]
mod common_noise;
fn check_samples(pre: &[f32], post: &[f32], rate: u32, scenario: &str, take: u32) -> f64 {
    let kinds = [
        "white_-120",
        "white_-100",
        "white_-85",
        "white_-60",
        "hum60_5",
        "hum50_5",
        "left_only",
        "gate_stops",
        "signal_only",
        "dc_-60",
        "digital_zero",
        "decay_10dB_s",
    ];
    let case = kinds.iter().position(|&n| n == scenario).unwrap();
    let mut rng = common_noise::Noise::new(
        1827 + u64::from(rate) * 100 + case as u64 * 13 + u64::from(take - 1),
    );
    let rms = 10_f64.powf(-85. / 20.);
    let mut diff = 0_f64;
    for i in 0..rate as usize {
        let t = i as f64 / f64::from(rate);
        let mut a = [0.; 2];
        let mut b = [0.; 2];
        match scenario {
            s if s.starts_with("white") => {
                let l = s.split_once('_').unwrap().1.parse::<f64>().unwrap();
                let v = 10_f64.powf(l / 20.);
                b = [rng.gaussian() * v, rng.gaussian() * v];
            }
            "hum50_5" | "hum60_5" => {
                let f = if scenario == "hum60_5" { 60. } else { 50. };
                let y = (1..=5)
                    .map(|j| {
                        2_f64.sqrt()
                            * 10_f64.powf((-70. - 6. * f64::from(j - 1)) / 20.)
                            * (std::f64::consts::TAU * f64::from(j) * f * t + 0.17 * f64::from(j))
                                .sin()
                    })
                    .sum::<f64>();
                b = [y; 2];
            }
            "left_only" => b[0] = rng.gaussian() * rms,
            "gate_stops" => {
                if i < (rate as usize * 3) / 4 {
                    b = [rng.gaussian() * rms, rng.gaussian() * rms]
                }
            }
            "signal_only" => {
                if i >= rate as usize / 4 && i < rate as usize / 2 {
                    let y = 0.01 * (std::f64::consts::TAU * 997. * t).sin();
                    a = [y; 2];
                    b = [y + rng.gaussian() * rms, y + rng.gaussian() * rms]
                }
            }
            "dc_-60" => b = [0.001; 2],
            "digital_zero" => {}
            "decay_10dB_s" => {
                let g = 10_f64.powf(-t / 2.);
                b = [g * rng.gaussian() * rms, g * rng.gaussian() * rms]
            }
            _ => panic!("unknown quiet fixture"),
        }
        for ch in 0..2 {
            for (expected, actual) in [
                (a[ch], f64::from(pre[i * 2 + ch])),
                (b[ch], f64::from(post[i * 2 + ch])),
            ] {
                let span = (expected - actual).abs();
                assert!(
                    span <= 1e-15_f64.max(2e-7 * expected.abs().max(actual.abs())),
                    "quiet fixture sample {i} ch {ch}"
                );
                diff = diff.max(span);
            }
        }
    }
    diff
}
#[test]
#[ignore = "exact N1827 synthetic quiet fixture, one rate/scenario/take"]
fn n1835_quiet_native() {
    let rate: u32 = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let scenario = env::var("KIRIN_N1835_RECIPE").unwrap();
    let take: u32 = env::var("KIRIN_N1835_TAKE").unwrap().parse().unwrap();
    let dir = PathBuf::from(env::var_os("KIRIN_N1835_PCM").unwrap());
    let source = env::var_os("KIRIN_N1835_QUIET_TSV").unwrap();
    let load = |role: &str| {
        let raw = fs::read(dir.join(format!("{role}.f32"))).unwrap();
        assert_eq!(raw.len(), rate as usize * 2 * 4);
        raw.as_chunks::<4>()
            .0
            .iter()
            .map(|b| f32::from_le_bytes(*b))
            .collect::<Vec<_>>()
    };
    let pre = load("PRE");
    let post = load("POST");
    let diff = check_samples(&pre, &post, rate, &scenario, take);
    assert!(
        diff <= 1e-6,
        "fixture independent cross-language sample difference {diff}"
    );

    let route = Route {
        plan: 1,
        prepare_epoch: 1,
        exact_pair: 1,
    };
    let clock = |pos| ProbeRenderClock {
        source: CaptureClockSource::StoppedPair,
        clock_id: 1,
        epoch: 1,
        position: pos,
    };
    let mut a = QuietInput::default();
    let mut b = QuietInput::default();
    for (i, (x, y)) in pre.chunks(1024).zip(post.chunks(1024)).enumerate() {
        let frames = (x.len() / 2) as u32;
        let pos = (i * 512) as i64;
        let left: Vec<_> = x.as_chunks::<2>().0.iter().map(|v| v[0]).collect();
        let right: Vec<_> = x.as_chunks::<2>().0.iter().map(|v| v[1]).collect();
        let facts = BlockEvidence {
            host: HostFormat {
                host_id: 1,
                host_version: 1,
                wrapper: Wrapper::Au,
            },
            sample_rate: rate,
            frames,
            transport: Transport::Stopped,
            recording: Some(false),
            offline: Some(false),
            bypass: Some(false),
            position: Some(pos),
            callback_ns: Some(i as u64 + 1),
            input_peak: Some(x.iter().map(|v| v.abs()).fold(0., f32::max)),
            route: Some(route),
            post_muted: None,
        };
        a.observe_pre(Some(&left), Some(&right), facts, Some(clock(pos)), route);
        b.observe_post(y, 2, frames, rate, Some(clock(pos)));
    }
    let actual = a.pair(&b, clock(i64::from(rate)), i64::from(rate), rate);
    let raw = |floor: QuietFloor| match floor {
        QuietFloor::VerifiedZero => None,
        QuietFloor::Measured(v) => Some(v),
    };
    let db = actual.and_then(|r| raw(r[1])).map(|x| 20. * x.log10());
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(out,"rate\tscenario\ttake\tid\tfamily\texpected_state\tactual_quiet_floor\tactual_floor_db\tactual_bits\tstatus").unwrap();
    let mut rows = 0;
    let mut unresolved = 0;
    let mut fail = 0;
    for row in BufReader::new(fs::File::open(source).unwrap())
        .lines()
        .skip(1)
    {
        let row = row.unwrap();
        let c: Vec<_> = row.split('\t').collect();
        assert_eq!(c.len(), 22);
        if c[0].parse::<u32>().unwrap() != rate
            || c[1] != scenario
            || c[2].parse::<u32>().unwrap() != take
        {
            continue;
        }
        rows += 1;
        // FULL uses the independent final-quarter band-noise product, not the
        // quiet-floor gate. Transfer/IMD scalar also requires a separate sweep.
        let status = if c[3] == "FULL" {
            "UNRESOLVED"
        } else if c[16] == "quiet_reference_candidate" && actual.is_some()
            || c[16] == "not_measured" && actual.is_none()
        {
            "PASS_GATE_ONLY"
        } else {
            "FAIL"
        };
        unresolved += usize::from(status == "UNRESOLVED");
        fail += usize::from(status == "FAIL");
        writeln!(
            out,
            "{}\t{}\t{}\t{}\t{}\t{}\t{actual:?}\t{}\t{}\t{status}",
            c[0],
            c[1],
            c[2],
            c[3],
            c[4],
            c[16],
            db.map(|v| format!("{v:.17e}")).unwrap_or_default(),
            db.map(|v| format!("{:016x}", v.to_bits()))
                .unwrap_or_default()
        )
        .unwrap();
    }
    assert_eq!(rows, 7);
    out.flush().unwrap();
    println!("QUIET rows={rows} failure={fail} unresolved={unresolved}");
    assert_eq!(fail + unresolved, 0);
}
