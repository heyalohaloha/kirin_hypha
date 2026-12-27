//! N1836 numeric subroutine only. No real capture IDs; invented IDs are used only
//! inside this synthetic math witness, never as production receipts.
use kirin_measure::{
    measure_auto_inventory::session::Cell,
    measure_dynamics_timing::{read_static_step, StaticStepReadback},
    measure_offline::{
        harmonics::Repeatability,
        level_frequency::{judge_gain, level_frequency_point, GridKey, GridTake},
    },
    measure_probe_signal::program::resolve_cell,
};
use sha2::{Digest, Sha256};
use std::{
    env, fs,
    io::{BufRead, BufReader, Write},
    num::NonZeroU64,
    path::PathBuf,
};
fn read(p: PathBuf) -> Vec<f32> {
    fs::read(p)
        .unwrap()
        .as_chunks::<4>()
        .0
        .iter()
        .map(|v| f32::from_le_bytes(*v))
        .collect()
}
fn hash(v: &[f32]) -> String {
    format!(
        "{:x}",
        Sha256::digest(v.iter().flat_map(|x| x.to_le_bytes()).collect::<Vec<_>>())
    )
}
fn as64(v: &[f32]) -> Vec<f64> {
    v.iter().map(|&x| f64::from(x)).collect()
}
#[test]
#[ignore = "N1836 isolated oracle, requires external generated file; math only"]
fn n1836_quick_fundamental() {
    let rate: u32 = env::var("KIRIN_N1836_RATE").unwrap().parse().unwrap();
    let ord: u32 = env::var("KIRIN_N1836_ORDINAL").unwrap().parse().unwrap();
    let recipe = env::var("KIRIN_N1836_RECIPE").unwrap();
    let variant = env::var("KIRIN_N1836_VARIANT").unwrap();
    let dir = PathBuf::from(env::var_os("KIRIN_N1836_PCM").unwrap());
    let source = env::var_os("KIRIN_N1836_TSV").unwrap();
    let mut selected = None;
    let mut baseline_no_fundamental = false;
    for line in BufReader::new(fs::File::open(source).unwrap())
        .lines()
        .skip(1)
    {
        let line = line.unwrap();
        let c: Vec<_> = line.split('\t').collect();
        if c[0].parse::<u32>().unwrap() == rate
            && c[1] == "baseline"
            && c[2].parse::<u32>().unwrap() == ord
            && c[9] == recipe
        {
            baseline_no_fundamental = c[10] == "no_fundamental";
        }
        if c[0].parse::<u32>().unwrap() == rate
            && c[1] == variant
            && c[2].parse::<u32>().unwrap() == ord
            && c[9] == recipe
        {
            assert!(selected.is_none());
            selected = Some(line);
        }
    }
    let line = selected.unwrap();
    let c: Vec<_> = line.split('\t').collect();
    assert_eq!(c.len(), 21);
    let nominal = if ord <= 13 {
        -24 + 12 * ((ord - 5) % 3) as i16
    } else {
        -42 + 6 * (ord - 14) as i16
    };
    let level = c[5].parse::<i16>().unwrap();
    let cell = if ord <= 13 {
        Cell::Gain([14, 34, 52][((ord - 5) / 3) as usize], level * 100)
    } else {
        Cell::Static(level * 100)
    };
    let table = resolve_cell(cell, rate, NonZeroU64::new(1).unwrap(), 9, 0.)
        .unwrap()
        .program;
    let pre = read(dir.join("pre.f32"));
    assert_eq!(pre.len(), c[6].parse::<usize>().unwrap());
    assert_eq!(hash(&pre), c[17]);
    let hz = c[4].parse::<f64>().unwrap();
    let delay = c[8].parse::<usize>().unwrap();
    let first = c[7].parse::<usize>().unwrap();
    let issued = table.table().samples();
    let input_difference = if issued.len() == pre.len() {
        Some(
            issued
                .iter()
                .zip(&pre)
                .map(|(&a, &b)| f64::from((a - b).abs()))
                .fold(0., f64::max),
        )
    } else {
        None
    };
    // -40 changes the commanded level, and the old ordinal's dwell may differ;
    // preserve that distinction, never promote it as original plan observation.
    if variant != "level_-40" {
        assert_eq!(level, nominal);
        assert!(input_difference.is_some_and(|v| v <= 2e-7));
    }
    let raw: [Vec<f32>; 3] = std::array::from_fn(|i| read(dir.join(format!("post{i}.f32"))));
    let posts: [&[f32]; 3] = std::array::from_fn(|i| {
        assert_eq!(raw[i].len(), pre.len() + delay);
        assert!(raw[i][..delay].iter().all(|x| *x == 0.));
        let p = &raw[i][delay..];
        assert_eq!(hash(p), c[18 + i]);
        p
    });
    let source64 = as64(&pre[first..]);
    let post64 = posts.map(|x| as64(&x[first..]));
    let bin = (hz * (pre.len() - first) as f64 / f64::from(rate)).round() as usize;
    let key = GridKey {
        bin,
        input_mdbfs: i32::from(level) * 1000,
    };
    let takes = std::array::from_fn(|i| GridTake {
        capture_id: 1 + i as u128,
        recipe_id: 1,
        pre: &source64,
        post: &post64[i],
        quiet_post: None,
    });
    let got = level_frequency_point(key, f64::from(rate), takes);
    let (mut raw_value, mut final_value, mut final_state) = (None, None, "not_measured".to_owned());
    let detail = match got {
        Ok(mut point) => {
            if let Repeatability::Measured { db, .. } = point.gain {
                raw_value = Some(db)
            };
            let all_pre = as64(&pre);
            let all_post = posts.map(as64);
            judge_gain(
                &mut point,
                [&all_pre; 3],
                [&all_post[0], &all_post[1], &all_post[2]],
                f64::from(rate),
            );
            final_state = format!("{:?}", point.gain);
            if let Repeatability::Measured { db, .. } = point.gain {
                final_value = Some(db)
            };
            format!("{:?}", point.unrested)
        }
        Err(e) => {
            format!("{:?}", e)
        }
    };
    let static_state = if c[3] == "Static" {
        let states = posts.map(|y| read_static_step(&pre, y, rate / 100, rate, -100.));
        if states
            .iter()
            .all(|x| matches!(x, Some(StaticStepReadback::Settled(_))))
        {
            "all_settled"
        } else {
            "missing_or_unsettled"
        }
    } else {
        "not_static"
    };
    let mut expected: Vec<f64> = c[11..14].iter().filter_map(|x| x.parse().ok()).collect();
    expected.sort_by(f64::total_cmp);
    let exp = if expected.len() == 3 {
        Some(expected[1])
    } else {
        None
    };
    // Synthetic finite observation, not native approval. If actual is a range,
    // keep it visible; no scalar is invented from it. Always compare raw scalar.
    let must_withhold =
        c[10] == "no_fundamental" || (variant == "noise_-80" && baseline_no_fundamental);
    let status = if must_withhold {
        if final_value.is_none() && !final_state.starts_with("Varying") {
            "EXPECT_NO_NUMERIC"
        } else {
            "FAIL_FALSE_VALUE"
        }
    } else {
        match (raw_value, exp) {
            (Some(v), Some(e)) if (v - e).abs() <= 0.1 => "RAW_CALC_MATCH",
            (None, None) => "NO_FUNDAMENTAL_CANDIDATE",
            (None, Some(_)) => "RANGE_OR_REJECTED_REVIEW",
            _ => "RAW_MISMATCH",
        }
    };
    let mut out = fs::File::create(env::var_os("KIRIN_N1836_OUTPUT").unwrap()).unwrap();
    writeln!(out,"rate\tordinal\trecipe\tvariant\traw_expected\traw_product\tfinal_product\tstate\tdetail\tstatic\tsource_diff\tstatus").unwrap();
    writeln!(out,"{rate}\t{ord}\t{recipe}\t{variant}\t{}\t{}\t{}\t{final_state}\t{detail}\t{static_state}\t{input_difference:?}\t{status}",exp.map(|v|v.to_string()).unwrap_or_default(),raw_value.map(|v|v.to_string()).unwrap_or_default(),final_value.map(|v|v.to_string()).unwrap_or_default()).unwrap();
    assert_ne!(status, "RAW_MISMATCH");
    assert_ne!(
        status, "FAIL_FALSE_VALUE",
        "supervisor required no scalar or numeric range on noise-only/missing fundamental"
    );
}
