//! Deterministic interleaving at the Watch latch update, without a DAW or real-time threads.
use super::*;
use crate::io_thread_post::tick::{compute_latched_display_for_post_project, MeasureResult};
use crate::LatchedPreReadiness;
use std::sync::{
    atomic::{AtomicU64, Ordering},
    Arc,
};

fn pre(name: &str, instance_id: &str) -> LatchedPre {
    let project = std::path::PathBuf::from("project");
    LatchedPre {
        name: name.into(),
        instance_id: instance_id.into(),
        project_dir: project.clone(),
        pre_json: project.join(instance_id).join("pre.json"),
        daw_session_id: Some("document".into()),
        host_process_id: None,
        readiness: LatchedPreReadiness::RestoredWaiting,
    }
}

#[test]
fn stale_watch_tick_cannot_clear_exact_restored_pre() {
    let root = tempfile::tempdir().unwrap();
    let slot = Mutex::new(None);
    let name = RwLock::new(String::new());
    let revision = Arc::new(AtomicU64::new(1));
    let observe: PairBindingGenerationFn = {
        let revision = Arc::clone(&revision);
        Arc::new(move || revision.load(Ordering::Acquire))
    };
    let old = WatchLatch::new(&slot, &name, &observe, 1, "", None);
    // Restoration commits B and the generation while owning the name/latch boundary.
    {
        let mut live = name.write().unwrap();
        *slot.lock().unwrap() = Some(pre("mix", "B"));
        *live = "mix".into();
        revision.store(2, Ordering::Release);
    }
    let layout =
        crate::plugin_data::MeasurementLayout::new(crate::channel_layout::ChannelLayout::stereo());
    let _ = compute_latched_display_for_post_project(
        root.path(),
        "",
        "project",
        "document",
        &MeasureResult::default(),
        &layout,
        None,
        false,
        true,
        &old,
    )
    .unwrap();
    assert_eq!(
        slot.lock()
            .unwrap()
            .as_ref()
            .map(|r| r.instance_id.as_str()),
        Some("B")
    );
    assert_eq!(revision.load(Ordering::Acquire), 2);
}

#[test]
fn stale_discovery_cannot_latch_same_name_over_restored_pre() {
    let slot = Mutex::new(None);
    let name = RwLock::new("mix".into());
    let revision = Arc::new(AtomicU64::new(1));
    let observe: PairBindingGenerationFn = {
        let revision = Arc::clone(&revision);
        Arc::new(move || revision.load(Ordering::Acquire))
    };
    let old = WatchLatch::new(&slot, &name, &observe, 1, "mix", None);
    assert!(old.initial().unwrap().is_none());
    let found_a = pre("mix", "A");
    {
        let _live = name.write().unwrap();
        *slot.lock().unwrap() = Some(pre("mix", "B"));
        revision.store(2, Ordering::Release);
    }
    assert!(!old.replace(None, Some(found_a.clone())));
    assert_eq!(
        slot.lock()
            .unwrap()
            .as_ref()
            .map(|r| r.instance_id.as_str()),
        Some("B")
    );
    // A fresh cycle must still be able to latch if there genuinely is no exact selection.
    {
        let _live = name.write().unwrap();
        *slot.lock().unwrap() = None;
        revision.store(3, Ordering::Release);
    }
    let new = WatchLatch::new(&slot, &name, &observe, 3, "mix", None);
    assert!(new.replace(None, Some(found_a)));
    assert_eq!(
        slot.lock()
            .unwrap()
            .as_ref()
            .map(|r| r.instance_id.as_str()),
        Some("A")
    );
}

#[test]
fn updated_claim_clock_cannot_label_an_old_comparison_observation() {
    let name = RwLock::new(String::from("mix"));
    let slot = Mutex::new(Some(pre("mix", "same-id")));
    let current: PairBindingGenerationFn = Arc::new(|| 8);
    let claim_clock = RwLock::new(4.0f64);
    let make = || WatchLatch::new(&slot, &name, &current, 8, "mix", Some("same-id"));
    let bind = || make().with_observation_metadata(Some("project"), &claim_clock, 4.0);
    let previous = bind();
    assert!(previous.commit_local_observation(false, |_| ()).is_some());
    *claim_clock.write().unwrap() = 5.0;
    assert!(previous.commit_local_observation(false, |_| ()).is_none());
}

#[test]
fn poisoned_claim_clock_still_validates_the_current_observation() {
    // v392g ④: a past panic while holding the claim clock must not stop Watch/Δ/Record updates.
    let name = RwLock::new(String::from("mix"));
    let slot = Mutex::new(Some(pre("mix", "same-id")));
    let current: PairBindingGenerationFn = Arc::new(|| 8);
    let claim_clock = Arc::new(RwLock::new(4.0f64));
    let poison = Arc::clone(&claim_clock);
    let _ = std::thread::spawn(move || {
        let _guard = poison.write().unwrap();
        panic!("poison the claim clock");
    })
    .join();
    assert!(claim_clock.is_poisoned());
    let latch = WatchLatch::new(&slot, &name, &current, 8, "mix", Some("same-id"))
        .with_observation_metadata(Some("project"), &claim_clock, 4.0);
    assert!(latch.commit_local_observation(false, |_| ()).is_some());
    assert_eq!(
        crate::pair_claim_index::read_pair_claimed_at(&claim_clock),
        Some(4.0)
    );
}
