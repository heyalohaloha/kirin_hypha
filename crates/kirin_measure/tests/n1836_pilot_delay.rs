use kirin_measure::{
    measure_probe_delay::{delay_reading, PilotTake},
    measure_probe_gate::Route,
    measure_probe_signal::{Probe, ProbePlan},
};
use std::{env, fs, path::Path};
fn pcm(p: &Path) -> Vec<f32> {
    let v = fs::read(p).unwrap();
    assert_eq!(v.len() % 4, 0);
    v.as_chunks::<4>()
        .0
        .iter()
        .map(|x| f32::from_le_bytes(*x))
        .collect()
}
#[test]
#[ignore = "supervisor native test, independent synthetic capture"]
fn n1836_pilot_known_delay() {
    let d = env::var("KIRIN_N1836_PILOT_DIR").unwrap();
    let d = Path::new(&d);
    let fs: u32 = env::var("KIRIN_N1836_RATE").unwrap().parse().unwrap();
    let v = env::var("KIRIN_N1836_VARIANT").unwrap();
    let recipe = env::var("KIRIN_N1836_RECIPE").unwrap();
    let expected = fs::read_to_string(env::var("KIRIN_N1836_PILOT_TSV").unwrap()).unwrap();
    let line = expected
        .lines()
        .skip(1)
        .find(|l| {
            let c: Vec<_> = l.split('\t').collect();
            c[0].parse::<u32>().unwrap() == fs && c[1] == v && c[2] == recipe
        })
        .unwrap();
    let c: Vec<_> = line.split('\t').collect();
    let p = pcm(&d.join("pilot.f32"));
    let table = ProbePlan {
        rate_hz: fs,
        seed: 0,
        sync_peak_dbfs: Some(-60.),
        probe: Probe::Sine {
            hz: 1000.,
            frames: fs / 10,
            peak_dbfs: -18.,
        },
    }
    .build_offline()
    .unwrap();
    assert_eq!(p.len(), table.sync_frames());
    let native = &table.samples()[..table.sync_frames()];
    assert!(p.iter().zip(native).all(|(a, b)| (a - b).abs() < 1e-8));
    let capture: [Vec<f32>; 3] = std::array::from_fn(|i| pcm(&d.join(format!("return{i}.f32"))));
    let lag = c[4].parse::<usize>().unwrap();
    let route = Route {
        plan: 1,
        prepare_epoch: 1,
        exact_pair: 1,
    };
    let takes = [0, 1, 2].map(|i| {
        PilotTake::from_capture(route, i as u64 + 1, fs, native, &capture[i], lag + 8).ok()
    });
    let r = match takes {
        [Some(a), Some(b), Some(c)] => delay_reading([a, b, c]).ok(),
        _ => None,
    };
    let actual = r.and_then(|q| q.single());
    println!("{fs}\t{v}\t{recipe}\t{:?}\t{:?}", r, actual);
    match c[5] {
        "value" => assert!(actual.is_some_and(|a| (a - lag as f64).abs() <= 1.)),
        "no_number" => assert!(actual.is_none()),
        "unresolved" => {
            assert_eq!(recipe, "half");
            assert!(actual.is_some_and(|a| (a - lag as f64).abs() <= 1.));
            println!("half direction optional; this API publishes delay only");
        }
        _ => panic!("unknown expectation"),
    }
}
