// Opt-in test: read the same independently generated f32/JSON fixture as
// scripts/measure_truth/compare_product.cpp. No devices, no product state.
use kirin_measure::channel_layout::{ChannelLayout, LayoutId};
use kirin_measure::engine::MeasureEngine;
use kirin_measure::stereo_meter::StereoMeter;
use serde_json::Value;
use sha2::{Digest, Sha256};
use std::fs;

#[test]
#[ignore = "needs generated fixtures: scripts/measure_truth/run_matrix.py"]
fn n1750_independent_meter_truth() {
    let root = std::env::var("KIRIN_N1750_FIXTURES").expect("explicit independent fixture root");
    let mut checked = 0;
    let mut failed = 0;
    let blocks = [32usize, 64, 480, 512, 1024, 2048];
    let mut files = fs::read_dir(root)
        .unwrap()
        .map(|e| e.unwrap().path())
        .filter(|p| p.extension().is_some_and(|e| e == "json"))
        .collect::<Vec<_>>();
    files.sort();
    assert!(!files.is_empty());
    for path in files {
        let j: Value = serde_json::from_slice(&fs::read(&path).unwrap()).unwrap();
        let rate = j["rate"].as_u64().unwrap() as u32;
        let frames = j["frames"].as_u64().unwrap() as usize;
        assert_eq!(j["channels"], 2);
        let raw = fs::read(path.with_extension("f32")).unwrap();
        assert_eq!(raw.len(), frames * 8);
        assert_eq!(
            format!("{:x}", Sha256::digest(&raw)),
            j["sha256"].as_str().unwrap()
        );
        let pcm = raw
            .as_chunks::<4>()
            .0
            .iter()
            .map(|b| f64::from(f32::from_le_bytes(*b)))
            .collect::<Vec<_>>();
        let sample = &j["expected"];
        let name = j["name"].as_str().unwrap();
        for block in blocks {
            let mut engine =
                MeasureEngine::new(rate, ChannelLayout::by_id(LayoutId::Stereo)).unwrap();
            let mut result = None;
            for part in pcm.chunks(2 * block) {
                if let Some(r) = engine.push(part) {
                    result = Some(r);
                }
            }
            let session = engine.finalize();
            let mut stereo =
                StereoMeter::new(rate, ChannelLayout::by_id(LayoutId::Stereo)).unwrap();
            for part in pcm.chunks_exact(rate as usize / 5) {
                assert!(stereo.push_observation(part));
            }
            let stereo = stereo.snapshot();
            let mut compare = |metric: &str,
                               actual: Option<f64>,
                               law: &str,
                               low: f64,
                               high: f64| {
                let Some(want) = sample[law].as_f64() else {
                    // A finite expected value is independent evidence. Missing
                    // short windows are not a test pass; true silence is tested
                    // independently as an explicit missing-state condition.
                    // Below -70 LUFS there is no momentary or short-term value.
                    let gated = name == "impulse" && (metric == "lufs_m" || metric == "lufs_s");
                    if gated && actual.is_none() {
                        println!("{metric}\t{name}\t{rate}\t{block}\tmissing\t{actual:?}\tmissing\tPASS\tbelow -70 LUFS has no value");
                        checked += 1;
                    } else if gated || (name == "silence" && actual.is_some() && metric != "lra") {
                        println!("{metric}\t{name}\t{rate}\t{block}\tmissing\t{actual:?}\tmissing\tFAIL\tstate");
                        failed += 1;
                        checked += 1;
                    } else {
                        println!("{metric}\t{name}\t{rate}\t{block}\tmissing\t{actual:?}\t-\tUNVERIFIED\tinsufficient/omitted expected window");
                    }
                    return;
                };
                checked += 1;
                let pass =
                    actual.is_some_and(|a| a.is_finite() && (low..=high).contains(&(a - want)));
                failed += usize::from(!pass);
                let scope = if name == "noise" && metric == "true_peak_session" {
                    "actual product Rust; full-band noise: interpolation characteristic of 4x 48-tap"
                } else {
                    "actual product Rust"
                };
                println!("{metric}\t{name}\t{rate}\t{block}\t{want:.12}\t{actual:?}\t{low}:{high}\t{}\t{scope}",if pass{"PASS"}else{"FAIL"});
            };
            if let Some(r) = result {
                if frames >= rate as usize * 4 / 10 {
                    compare("lufs_m", r.lufs_m, "lufs_m", -0.1, 0.1);
                    compare("crest", r.crest, "crest_400ms", -0.1, 0.1);
                }
                if frames >= rate as usize * 3 {
                    compare("lufs_s", r.lufs_s, "lufs_s", -0.1, 0.1);
                    compare("psr", r.psr, "psr_db", -0.1, 0.1);
                }
            }
            compare("lufs_i", session.lufs_i, "lufs_i", -0.1, 0.1);
            compare("lra", session.lra, "lra", -1., 1.);
            compare(
                "true_peak_session",
                session.max_true_peak,
                "true_peak_db",
                if name == "tp45" {
                    -0.2
                } else if name == "noise" {
                    // Full-band white noise records what 4x/48-tap interpolation reads
                    // near Nyquist; "noise035" (below 0.35 fs) is the judged case.
                    -1.4
                } else if name.starts_with("standard_tp") {
                    -0.4
                } else if name.starts_with("tp") && rate > 80_000 {
                    -0.7
                } else {
                    -0.6
                },
                0.2,
            );
            let max = |v: &[Option<f64>]| v.iter().flatten().copied().reduce(f64::max);
            compare(
                "sample_peak_hold",
                max(&stereo.sample_peak_hold_dbfs),
                "sample_peak_hold_db",
                -0.01,
                0.01,
            );
            if frames >= rate as usize / 10 {
                compare(
                    "sample_peak_latest",
                    max(&stereo.sample_peak_dbfs),
                    "sample_peak_100ms_db",
                    -0.01,
                    0.01,
                );
            }
            if frames >= rate as usize * 3 / 10 {
                compare("vu_left", stereo.vu_dbfs[0], "vu_left_dbfs", -0.1, 0.1);
                compare("vu_right", stereo.vu_dbfs[1], "vu_right_dbfs", -0.1, 0.1);
            }
            if frames >= rate as usize * 3 {
                compare(
                    "correlation",
                    stereo.correlation,
                    "correlation_3s",
                    -0.01,
                    0.01,
                );
            }
        }
    }
    assert!(checked > 0);
    assert_eq!(
        failed, 0,
        "{failed}/{checked} independent numeric rows outside fixed tolerance"
    );
}

#[test]
#[ignore = "needs generated fixtures: scripts/measure_truth/run_matrix.py"]
fn n1750_independent_signal_and_sound_values() {
    use kirin_measure::measure_offline::harmonics::{analyze_coherent_tone, Level};
    use kirin_measure::measure_probe_delay::estimate_pilot_delay;
    use kirin_measure::measure_probe_response::static_gain;
    let root = std::env::var("KIRIN_N1750_PAIRS").expect("explicit synthetic pair fixture root");
    let mut checked = 0;
    let mut failed = 0;
    // Every pair is read before anything is judged.
    let mut spectrum_failed = 0;
    for entry in fs::read_dir(root).unwrap() {
        let path = entry.unwrap().path();
        let Some(file) = path.file_name().and_then(|s| s.to_str()) else {
            continue;
        };
        let Some(base) = file.strip_suffix(".pair.json") else {
            continue;
        };
        let j: Value = serde_json::from_slice(&fs::read(&path).unwrap()).unwrap();
        let rate = j["rate"].as_u64().unwrap() as u32;
        let get = |side: &str| {
            let raw = fs::read(path.with_file_name(format!("{base}.{side}.f32"))).unwrap();
            assert_eq!(
                format!("{:x}", Sha256::digest(&raw)),
                j[format!("{side}_sha256")].as_str().unwrap()
            );
            raw.as_chunks::<4>()
                .0
                .iter()
                .map(|b| f32::from_le_bytes(*b))
                .collect::<Vec<_>>()
        };
        let pre = get("pre");
        let post = get("post");
        let mut report = |metric: &str, actual: Option<f64>, limit: f64| {
            let Some(want) = j["expected"][metric].as_f64() else {
                println!("{metric}\t{base}\t{rate}\t-\tmissing\t{actual:?}\t-\tUNVERIFIED\tpair");
                return;
            };
            checked += 1;
            let pass = actual.is_some_and(|a| a.is_finite() && (a - want).abs() <= limit);
            failed += usize::from(!pass);
            println!("{metric}\t{base}\t{rate}\t-\t{want:.12}\t{actual:?}\t{limit}\t{}\tactual product pair calculation",if pass{"PASS"}else{"FAIL"});
        };
        for (law, scope) in [
            (
                "spectrum_full",
                kirin_measure::spectrum::SpectrumScope::Full,
            ),
            ("spectrum_low", kirin_measure::spectrum::SpectrumScope::Low),
        ] {
            if let Some(q) = j["expected"].get(law) {
                use kirin_measure::spectrum::SpectrumAnalyzer;
                let mut engine = SpectrumAnalyzer::new_for_scope(rate, scope).unwrap();
                let count = engine.aperture_samples();
                assert_eq!(count, q["aperture"].as_u64().unwrap() as usize);
                let result = engine
                    .analyze(&pre[..count], None, count as i64, 1)
                    .unwrap();
                let expected = q["bands"].as_array().unwrap();
                assert_eq!(expected.len(), result.dbfs.len());
                // Strong, resolved bins have a numeric accuracy criterion;
                // very low bins are listed but not recast as measured power.
                let mut total = 0;
                let mut mismatched = 0;
                for (i, (wanted, actual)) in expected.iter().zip(result.dbfs).enumerate() {
                    let x = wanted.as_f64().unwrap();
                    if x < -90. {
                        continue;
                    }
                    total += 1;
                    let pass = (x - f64::from(actual)).abs() <= 0.1;
                    mismatched += usize::from(!pass);
                    println!("{law}:{i}\t{base}\t{rate}\t-\t{x:.12}\t{actual}\t0.1\t{}\tactual product spectrum power",if pass{"PASS"}else{"FAIL"});
                }
                assert!(total > 0);
                // Separate aperture energy, before display floor.
                let energy = q["energy"].as_f64().unwrap();
                assert!((result.windowed_energy / energy - 1.).abs() <= 0.001);
                spectrum_failed += mismatched;
            }
        }
        if j["kind"] == "attack" {
            let wanted = j["expected"]["attack_ms_10_90"].as_f64().unwrap();
            let a = kirin_measure::measure_low_band::gain_transition_bounds(&pre, 0., 1., 1, rate);
            assert!(a.is_some_and(|x| x.lower_ms <= wanted && x.upper_ms >= wanted));
            continue;
        }
        if j["kind"] == "spectrumlow" {
            continue;
        }
        if j["kind"] == "delay" {
            report(
                "lag_samples",
                estimate_pilot_delay(&pre, &post, rate, post.len() - pre.len())
                    .ok()
                    .map(|x| x.lag_samples),
                0.05,
            );
        } else {
            report(
                "static_gain_db",
                static_gain(&pre, &post).ok().map(|x| x.gain_db),
                0.01,
            );
            let a = pre.iter().map(|&v| f64::from(v)).collect::<Vec<_>>();
            let b = post.iter().map(|&v| f64::from(v)).collect::<Vec<_>>();
            if let Ok(h) = analyze_coherent_tone(&a, &b, None, f64::from(rate), 1000) {
                report(
                    "fundamental_gain_db",
                    Some(h.post_fundamental_dbfs - h.pre_fundamental_dbfs),
                    0.01,
                );
                let level = match h.thd_db {
                    Level::ObservedDb(x) => Some(x),
                    _ => None,
                };
                report("thd_db", level, 0.1);
            } else {
                report("fundamental_gain_db", None, 0.01);
                report("thd_db", None, 0.1);
            }
            let meter = |pcm: &[f64]| {
                let mut m = MeasureEngine::new(rate, ChannelLayout::by_id(LayoutId::Mono)).unwrap();
                let mut result = None;
                for part in pcm.chunks(480) {
                    if let Some(r) = m.push(part) {
                        result = Some(r);
                    }
                }
                result.and_then(|r| r.lufs_m)
            };
            let l = meter(&a);
            let r = meter(&b);
            report("pre_lufs_m", l, 0.1);
            report("post_lufs_m", r, 0.1);
            report("delta_lu", l.zip(r).map(|(l, r)| r - l), 0.1);
        }
    }
    assert!(checked > 0);
    assert_eq!(
        failed, 0,
        "{failed}/{checked} paired calculation rows outside tolerance"
    );
    assert_eq!(spectrum_failed, 0, "spectrum bands outside 0.1 dB");
}
