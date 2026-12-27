use super::*;
use std::sync::atomic::AtomicU64;

/// 既存の Δ 試験はすべて同じ配置どうしの対である。fixture にその事実を書く（B-976）。
fn stereo_layout() -> crate::plugin_data::MeasurementLayout {
    crate::plugin_data::MeasurementLayout::new(crate::channel_layout::ChannelLayout::stereo())
}

fn stereo_layout_json() -> String {
    serde_json::to_string(&stereo_layout()).unwrap()
}

fn isolated_project_dir() -> PathBuf {
    static COUNTER: AtomicU64 = AtomicU64::new(0);
    let n = COUNTER.fetch_add(1, Ordering::Relaxed);
    let pid = std::process::id();
    let dir = std::env::temp_dir()
        .join(format!("kirin_compute_delta_test_{pid}_{n}"))
        .join("ph");
    let _ = fs::remove_dir_all(&dir);
    fs::create_dir_all(&dir).unwrap();
    dir
}

fn write_pre(project_dir: &Path, instance_id: &str, t: &str, lufs: f64) {
    let dir = project_dir.join(instance_id);
    fs::create_dir_all(&dir).unwrap();
    let json = format!(
        r#"{{"v":2,"role":"PRE","instance_id":"{instance_id}","signal_state":"active","t":"{t}","lufs_m":{lufs},"true_peak":-1.0,"crest":12.0,"psr":8.0,"layout":{stereo}}}"#,
        stereo = stereo_layout_json()
    );
    fs::write(dir.join("pre.json"), json).unwrap();
}

fn write_pre_with_short_term(
    project_dir: &Path,
    instance_id: &str,
    t: &str,
    lufs_m: f64,
    lufs_s: f64,
) {
    let dir = project_dir.join(instance_id);
    fs::create_dir_all(&dir).unwrap();
    let json = format!(
        r#"{{"v":2,"role":"PRE","instance_id":"{instance_id}","signal_state":"active","t":"{t}","lufs_m":{lufs_m},"lufs_s":{lufs_s},"true_peak":-1.0,"crest":12.0,"psr":8.0,"layout":{stereo}}}"#,
        stereo = stereo_layout_json()
    );
    fs::write(dir.join("pre.json"), json).unwrap();
}

fn write_pre_named(project_dir: &Path, instance_id: &str, name: &str, t: &str, lufs: f64) {
    let dir = project_dir.join(instance_id);
    fs::create_dir_all(&dir).unwrap();
    let json = format!(
        r#"{{"v":2,"role":"PRE","instance_id":"{instance_id}","name":"{name}","signal_state":"active","t":"{t}","lufs_m":{lufs},"true_peak":-1.0,"crest":12.0,"psr":8.0,"layout":{stereo}}}"#,
        stereo = stereo_layout_json()
    );
    fs::write(dir.join("pre.json"), json).unwrap();
}

#[test]
fn no_pre_dir_returns_no_pre_mode() {
    let pd = isolated_project_dir();
    let result = compute_delta_with_state(
        &pd,
        &MeasureResult {
            lufs_m: Some(-10.0),
            true_peak: Some(-1.0),
            crest: Some(12.0),
            ..Default::default()
        },
        &stereo_layout(),
        None,
    )
    .unwrap();
    assert_eq!(result.0.mode, DeltaMode::NoPre);
}

#[test]
fn short_term_delta_is_additive_across_old_and_new_pre_json() {
    let pd = isolated_project_dir();
    let now = chrono::Utc::now()
        .format("%Y-%m-%dT%H:%M:%S%.3fZ")
        .to_string();
    let post = MeasureResult {
        lufs_m: Some(-10.0),
        lufs_s: Some(-11.0),
        ..MeasureResult::default()
    };

    write_pre(&pd, "pre-old", &now, -14.0);
    let old = compute_delta_with_state(&pd, &post, &stereo_layout(), None)
        .unwrap()
        .0;
    assert_eq!(old.mode, DeltaMode::Active);
    assert_eq!(old.lufs, Some(4.0));
    assert_eq!(
        old.lufs_s, None,
        "a legacy PRE without lufs_s must keep existing deltas and expose ΔS as unavailable"
    );

    fs::remove_dir_all(pd.join("pre-old")).unwrap();
    write_pre_with_short_term(&pd, "pre-new", &now, -14.0, -15.0);
    let new = compute_delta_with_state(&pd, &post, &stereo_layout(), None)
        .unwrap()
        .0;
    assert_eq!(new.mode, DeltaMode::Active);
    assert_eq!(new.lufs, Some(4.0));
    assert_eq!(new.lufs_s, Some(4.0));
}

#[test]
fn single_instance_pass_through_when_no_pair() {
    let pd = isolated_project_dir();
    let now = chrono::Utc::now()
        .format("%Y-%m-%dT%H:%M:%S%.3fZ")
        .to_string();
    write_pre(&pd, "iid-A", &now, -14.0);

    let result = compute_delta_with_state(
        &pd,
        &MeasureResult {
            lufs_m: Some(-10.0),
            true_peak: Some(-1.0),
            crest: Some(12.0),
            ..Default::default()
        },
        &stereo_layout(),
        None,
    )
    .unwrap();
    assert_eq!(result.0.mode, DeltaMode::Active);
    assert!(result.0.lufs.is_some());
}

#[test]
fn record_signal_subdir_is_skipped() {
    let pd = isolated_project_dir();
    let signal_dir = pd.join(SIGNALS_SUBDIR);
    fs::create_dir_all(&signal_dir).unwrap();
    fs::write(signal_dir.join("post-1.json"), b"{}").unwrap();
    let result = compute_delta_with_state(
        &pd,
        &MeasureResult {
            lufs_m: Some(-10.0),
            true_peak: Some(-1.0),
            crest: Some(12.0),
            ..Default::default()
        },
        &stereo_layout(),
        None,
    )
    .unwrap();
    assert_eq!(result.0.mode, DeltaMode::NoPre);
}

#[test]
fn pair_filter_skips_non_matching_name() {
    let pd = isolated_project_dir();
    let now = chrono::Utc::now()
        .format("%Y-%m-%dT%H:%M:%S%.3fZ")
        .to_string();
    write_pre_named(&pd, "iid-A", "snare", &now, -14.0);
    write_pre_named(&pd, "iid-B", "kick", &now, -15.0);

    let result = compute_delta_with_state(
        &pd,
        &MeasureResult {
            lufs_m: Some(-10.0),
            true_peak: Some(-1.0),
            crest: Some(12.0),
            ..Default::default()
        },
        &stereo_layout(),
        Some("snare"),
    )
    .unwrap();
    assert_eq!(result.0.mode, DeltaMode::Active);
    let delta_lufs = result.0.lufs.expect("delta.lufs should be Some");
    assert!(
        (delta_lufs - 4.0).abs() < 0.01,
        "expected Δ from iid-A (snare) ~+4.0, got {delta_lufs}"
    );
}

#[test]
fn pair_filter_picks_max_t_within_pair() {
    let pd = isolated_project_dir();
    let base = chrono::Utc::now();
    let fmt_t = |secs_ago: i64| {
        (base - chrono::Duration::seconds(secs_ago))
            .format("%Y-%m-%dT%H:%M:%S%.3fZ")
            .to_string()
    };
    write_pre_named(&pd, "iid-snare-old", "snare", &fmt_t(2), -14.0);
    write_pre_named(&pd, "iid-snare-new", "snare", &fmt_t(1), -16.0);
    write_pre_named(&pd, "iid-kick", "kick", &fmt_t(0), -12.0);

    let result = compute_delta_with_state(
        &pd,
        &MeasureResult {
            lufs_m: Some(-10.0),
            true_peak: Some(-1.0),
            crest: Some(12.0),
            ..Default::default()
        },
        &stereo_layout(),
        Some("snare"),
    )
    .unwrap();
    assert_eq!(result.0.mode, DeltaMode::Active);
    let delta_lufs = result.0.lufs.expect("delta.lufs should be Some");
    assert!(
        (delta_lufs - 6.0).abs() < 0.01,
        "expected Δ from snare-new ~+6.0, got {delta_lufs}"
    );
}

#[test]
fn pair_filter_zero_match_falls_to_no_pre() {
    let pd = isolated_project_dir();
    let now = chrono::Utc::now()
        .format("%Y-%m-%dT%H:%M:%S%.3fZ")
        .to_string();
    write_pre_named(&pd, "iid-A", "snare", &now, -14.0);
    write_pre_named(&pd, "iid-B", "kick", &now, -15.0);

    let result = compute_delta_with_state(
        &pd,
        &MeasureResult {
            lufs_m: Some(-10.0),
            true_peak: Some(-1.0),
            crest: Some(12.0),
            ..Default::default()
        },
        &stereo_layout(),
        Some("vocal"),
    )
    .unwrap();
    assert_eq!(result.0.mode, DeltaMode::NoPre);
    assert!(result.0.lufs.is_none());
}

#[test]
fn no_pair_with_multiple_instances_falls_to_no_pre() {
    let pd = isolated_project_dir();
    let now = chrono::Utc::now()
        .format("%Y-%m-%dT%H:%M:%S%.3fZ")
        .to_string();
    write_pre(&pd, "iid-A", &now, -14.0);
    write_pre(&pd, "iid-B", &now, -15.0);

    let result = compute_delta_with_state(
        &pd,
        &MeasureResult {
            lufs_m: Some(-10.0),
            true_peak: Some(-1.0),
            crest: Some(12.0),
            ..Default::default()
        },
        &stereo_layout(),
        None,
    )
    .unwrap();
    assert_eq!(result.0.mode, DeltaMode::NoPre);
    assert!(result.0.lufs.is_none());
}

#[test]
fn n1825_old_pre_psr_stays_numeric_but_never_enters_mixed_delta() {
    let pd = isolated_project_dir();
    let now = chrono::Utc::now()
        .format("%Y-%m-%dT%H:%M:%S%.3fZ")
        .to_string();
    write_pre_with_short_term(&pd, "pre", &now, -14., -15.);
    let path = pd.join("pre").join("pre.json");
    let before = fs::read(&path).unwrap();
    let post = MeasureResult {
        lufs_m: Some(-10.),
        lufs_s: Some(-11.),
        psr: Some(10.),
        ..Default::default()
    };
    let old = compute_delta_with_state(&pd, &post, &stereo_layout(), None)
        .unwrap()
        .0;
    assert_eq!(old.psr, None);
    assert_eq!(old.lufs_s, Some(4.));
    let mut value: serde_json::Value = serde_json::from_slice(&before).unwrap();
    assert_eq!(value["psr"].as_f64(), Some(8.));
    assert_eq!(fs::read(&path).unwrap(), before);
    value["psr_window_ms"] = serde_json::json!(3000);
    fs::write(&path, serde_json::to_vec(&value).unwrap()).unwrap();
    let new = compute_delta_with_state(&pd, &post, &stereo_layout(), None)
        .unwrap()
        .0;
    assert_eq!(new.psr, Some(2.));
    assert_eq!(new.lufs_s, Some(4.));
}

// H751: only the explicitly isolated subprocess may enter this fixture.
// No application directory, clock, host project or device is touched.
#[cfg(unix)]
#[test]
#[ignore = "invoked by H751 native 25-pair subprocess runner"]
fn h751_native_locale_child() {
    let locale = std::ffi::CString::new(std::env::var("LC_ALL").unwrap()).unwrap();
    assert!(!unsafe { libc::setlocale(libc::LC_ALL, locale.as_ptr()) }.is_null());
    let dir = std::path::PathBuf::from(std::env::var_os("H751_TEST_DIR").unwrap());
    assert!(
        dir.is_absolute()
            && dir
                .file_name()
                .unwrap()
                .to_string_lossy()
                .starts_with("TEST ONLY ")
    );
    let step = std::env::var("H751_TEST_STEP").unwrap();

    let pre_dir = dir.join("fixture-pre");
    if step == "send" {
        std::fs::create_dir_all(&pre_dir).unwrap();
        let source = MeasureResult {
            lufs_m: Some(-13.25),
            lufs_s: Some(-14.125),
            true_peak: Some(-1.125),
            ..Default::default()
        };
        let wire = crate::io_thread_pre::serialize_pre_json(
            "fixture-pre",
            "TEST ONLY 日本語 🧪",
            SignalState::Active,
            &source,
        );
        let mut json: serde_json::Value = serde_json::from_str(&wire).unwrap();
        // The isolate supplies the declared pair map just as the existing delta fixture does.
        json["layout"] = serde_json::to_value(stereo_layout()).unwrap();
        assert_eq!(
            json["lufs_m"].as_f64().unwrap().to_bits(),
            (-13.25f64).to_bits()
        );
        std::fs::write(pre_dir.join("pre.json"), serde_json::to_vec(&json).unwrap()).unwrap();
    } else if step == "receive" {
        let post = MeasureResult {
            lufs_m: Some(-10.75),
            lufs_s: Some(-13.0),
            true_peak: Some(-1.0),
            ..Default::default()
        };
        let (d, state) = compute_delta_with_state(&dir, &post, &stereo_layout(), None).unwrap();
        assert_eq!(d.mode, DeltaMode::Active);
        assert_eq!(state, Some(SignalState::Active));
        assert_eq!(d.lufs.unwrap().to_bits(), 2.5f64.to_bits());
        assert_eq!(d.lufs_s.unwrap().to_bits(), 1.125f64.to_bits());
        assert_eq!(d.tp.unwrap().to_bits(), 0.125f64.to_bits());
        std::fs::write(
            dir.join("native-pre-receipt.json"),
            serde_json::to_vec(&[d.lufs, d.lufs_s, d.tp]).unwrap(),
        )
        .unwrap();
    } else if step == "verify" {
        let bytes = std::fs::read(dir.join("native-pre-receipt.json")).unwrap();
        let d: [Option<f64>; 3] = serde_json::from_slice(&bytes).unwrap();
        assert_eq!(d, [Some(2.5), Some(1.125), Some(0.125)]);
    } else {
        panic!("only send/receive/verify are allowed");
    }
}
