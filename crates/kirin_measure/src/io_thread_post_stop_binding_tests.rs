//! Exercise the actual Watch tick, not only the display projection.
use super::*;
use crate::{ComparisonReason, ComparisonState, LatchedPreReadiness};

struct Fixture {
    directory: tempfile::TempDir,
    pre: std::path::PathBuf,
    latched: Mutex<Option<LatchedPre>>,
    delta: Arc<Mutex<DeltaResult>>,
    signal: Arc<crate::SignalStateWord>,
    name: String,
}

impl Fixture {
    fn new(name: &str) -> Self {
        let directory = tempfile::tempdir().unwrap();
        let project = directory.path().join("project");
        let pre = project.join("pre").join("pre.json");
        fs::create_dir_all(pre.parent().unwrap()).unwrap();
        let fixture = Self {
            latched: Mutex::new(Some(LatchedPre {
                name: name.into(),
                instance_id: "pre".into(),
                project_dir: project,
                pre_json: pre.clone(),
                daw_session_id: None,
                host_process_id: Some(crate::post_candidates::current_host_process_id()),
                readiness: LatchedPreReadiness::Confirmed,
            })),
            directory,
            pre,
            delta: Arc::new(Mutex::new(DeltaResult::default())),
            signal: Arc::new(crate::SignalStateWord::new(SignalState::Active)),
            name: name.into(),
        };
        fixture.write_pre("active");
        fixture
    }

    fn write_pre(&self, state: &str) {
        let layout = crate::plugin_data::MeasurementLayout::new(
            crate::channel_layout::ChannelLayout::stereo(),
        );
        let json = serde_json::json!({
            "v": 2, "role": "PRE", "instance_id": "pre", "name": self.name,
            "host_process_id": crate::post_candidates::current_host_process_id(),
            "signal_state": state, "t": chrono::Utc::now().to_rfc3339(),
            "lufs_m": -14.0, "true_peak": -1.0, "crest": 12.0, "layout": layout
        });
        fs::write(&self.pre, serde_json::to_vec(&json).unwrap()).unwrap();
    }

    fn tick(&self) -> DeltaResult {
        self.tick_with_latch(WatchLatch::from(&self.latched))
    }

    fn tick_with_latch(&self, latch: WatchLatch<'_>) -> DeltaResult {
        let root = self.directory.path();
        let post_dir = root.join("project").join("post");
        let exact = crate::paired_pre_instance_id(&self.latched);
        run_tick(
            &root.join("project"),
            root,
            &mut PostDiscoveryState::new(),
            &post_dir,
            &post_dir.join("post.json"),
            "post",
            "owner",
            &Arc::new(Mutex::new(MeasureResult {
                lufs_m: Some(-10.0),
                true_peak: Some(-1.0),
                ..Default::default()
            })),
            &crate::plugin_data::MeasurementLayout::new(
                crate::channel_layout::ChannelLayout::stereo(),
            ),
            &self.delta,
            &self.signal,
            &self.name,
            12.5,
            1,
            exact.as_deref(),
            "project",
            "daw",
            false,
            latch,
            false,
            None,
            None,
        )
        .unwrap();
        self.delta.lock().unwrap().clone()
    }
}

#[test]
fn unnamed_exact_pair_stops_without_no_pre_and_resumes_without_reselection() {
    let f = Fixture::new("");
    assert_eq!(f.tick().comparison.state, ComparisonState::Active);
    f.write_pre("inactive");
    crate::store_signal_state(&f.signal, SignalState::Inactive);
    for _ in 0..90 {
        let delta = f.tick();
        assert_ne!(delta.mode, DeltaMode::NoPre);
        assert_eq!(delta.comparison.reason, ComparisonReason::LocalInactive);
        std::thread::sleep(std::time::Duration::from_millis(100));
    }
    assert_eq!(
        crate::paired_pre_instance_id(&f.latched).as_deref(),
        Some("pre")
    );
    crate::store_signal_state(&f.signal, SignalState::Active);
    f.write_pre("active"); // The real PRE publishes a new snapshot when playback resumes.
    assert_eq!(f.tick().comparison.state, ComparisonState::Active);
}

#[test]
fn pre_stop_retains_exact_pair_but_a_real_unbind_is_no_pair() {
    let f = Fixture::new("");
    assert_eq!(f.tick().comparison.state, ComparisonState::Active);
    f.write_pre("inactive");
    assert_eq!(f.tick().comparison.reason, ComparisonReason::PreInactive);
    f.write_pre("active");
    assert_eq!(f.tick().comparison.state, ComparisonState::Active);
    f.latched.lock().unwrap().take();
    fs::remove_file(&f.pre).unwrap();
    for state in [SignalState::Active, SignalState::Inactive] {
        crate::store_signal_state(&f.signal, state);
        assert_eq!(f.tick().comparison.reason, ComparisonReason::NoPair);
    }
}

#[test]
fn unresolved_name_is_not_an_exact_pair_during_stop() {
    let f = Fixture::new("missing");
    f.latched.lock().unwrap().take();
    fs::remove_file(&f.pre).unwrap();
    crate::store_signal_state(&f.signal, SignalState::Inactive);
    assert_eq!(f.tick().comparison.reason, ComparisonReason::NoPair);
}

#[test]
fn local_bypass_has_its_own_reason_and_resume_drops_it() {
    let f = Fixture::new("");
    crate::store_signal_state(&f.signal, SignalState::Bypassed);
    assert_eq!(f.tick().comparison.reason, ComparisonReason::LocalBypassed);
    crate::store_signal_state(&f.signal, SignalState::Active);
    assert_eq!(f.tick().comparison.reason, ComparisonReason::None);
}

#[test]
fn local_delta_is_not_overwritten_when_the_observation_generation_moves_after_read() {
    use std::sync::atomic::{AtomicU64, Ordering};
    let fixture = Fixture::new("mix");
    assert_eq!(fixture.tick().comparison.state, ComparisonState::Active);
    let path = fixture.directory.path().join("project/post/post.json");
    let prior_json = fs::read(&path).unwrap();
    let before = DeltaResult {
        lufs: Some(18.0),
        ..Default::default()
    };
    *fixture.delta.lock().unwrap() = before.clone();
    let name = std::sync::RwLock::new("mix".to_owned());
    let revision = Arc::new(AtomicU64::new(1));
    let next_read = revision.clone();
    let observe: crate::io_thread_post::PairBindingGenerationFn =
        Arc::new(move || next_read.fetch_add(1, Ordering::AcqRel).min(2));
    let latch = WatchLatch::new(&fixture.latched, &name, &observe, 1, "mix", Some("pre"));
    let after = fixture.tick_with_latch(latch);
    assert_eq!(after.lufs, before.lufs);
    assert_eq!(fs::read(&path).unwrap(), prior_json);
    assert_eq!(
        crate::paired_pre_instance_id(&fixture.latched).as_deref(),
        Some("pre")
    );
}
