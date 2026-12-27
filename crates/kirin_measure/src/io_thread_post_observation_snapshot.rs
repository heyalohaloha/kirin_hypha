//! POST snapshot publication, Watch ownership, and Record-display publication.

use std::path::{Path, PathBuf};

use crate::pre_discovery::PostDiscoveryState;
use crate::storage::PlatformPaths;

use crate::io_thread_post::tick::{run_tick, WatchLatch};

#[path = "io_thread_post_record_delta.rs"]
mod record_delta;

use super::pair::PostPairSnapshot;
use super::runtime::{PostObservationIdentity, PostObservationRuntime};

pub(super) struct PostSnapshotLocation {
    project_dir: PathBuf,
    pub(super) instance_dir: PathBuf,
    post_file: PathBuf,
    pub(super) watch_bound: bool,
}

pub(super) enum PostCycle {
    Ordinary { comparison_audition_active: bool },
    Watch,
}

pub(super) struct PostSnapshotPublisher {
    record_delta: record_delta::RecordDeltaCache,
    meter_history: Option<std::sync::Arc<crate::MeterDeltaHistoryExchange>>,
    kirin_root: PathBuf,
    discovery: PostDiscoveryState,
    watch_lease: crate::watch_snapshot_lease::WatchSnapshotLease,
}

impl PostSnapshotPublisher {
    pub(super) fn new(
        meter_history: Option<std::sync::Arc<crate::MeterDeltaHistoryExchange>>,
    ) -> Self {
        Self {
            record_delta: Default::default(),
            meter_history,
            kirin_root: PlatformPaths::current_kirin_tmp_root(),
            discovery: PostDiscoveryState::new(),
            watch_lease: crate::watch_snapshot_lease::WatchSnapshotLease::new(),
        }
    }

    pub(super) fn kirin_root(&self) -> &Path {
        &self.kirin_root
    }

    pub(super) fn prepare(&mut self, identity: &PostObservationIdentity) -> PostSnapshotLocation {
        let guarded_project = crate::path_identity::guard_path_component(
            &identity.project_hash,
            "io_thread_post.post_json.project_hash",
        );
        let guarded_instance = crate::path_identity::guard_path_component(
            &identity.instance_id,
            "io_thread_post.post_json.instance_id",
        );
        let project_dir = self.kirin_root.join(&*guarded_project);
        let instance_dir = project_dir.join(&*guarded_instance);
        let post_file = instance_dir.join("post.json");
        let watch_bound = self
            .watch_lease
            .bind(&instance_dir)
            .map_err(|error| log::warn!("[IOThread POST] watch lease bind error: {}", error))
            .is_ok();
        PostSnapshotLocation {
            project_dir,
            instance_dir,
            post_file,
            watch_bound,
        }
    }

    pub(super) fn publish(
        &mut self,
        location: &PostSnapshotLocation,
        runtime: &PostObservationRuntime,
        identity: &PostObservationIdentity,
        pair: &PostPairSnapshot,
        latched_pre: WatchLatch<'_>,
        cycle: PostCycle,
    ) -> bool {
        let (recording, stable_generation) = runtime.stable_record_generation();
        let (comparison_audition_active, stable_generation) = match cycle {
            PostCycle::Ordinary {
                comparison_audition_active,
            } => (comparison_audition_active, stable_generation),
            PostCycle::Watch => (
                runtime
                    .comparison_audition_active
                    .load(std::sync::atomic::Ordering::Acquire),
                None,
            ),
        };
        let mut observation = None;
        let written = match run_tick(
            &location.project_dir,
            &self.kirin_root,
            &mut self.discovery,
            &location.instance_dir,
            &location.post_file,
            &identity.instance_id,
            self.watch_lease.owner_id(),
            &runtime.post_result,
            &runtime.post_layout,
            &runtime.delta_result,
            &runtime.signal_state,
            &pair.name,
            pair.claimed_at,
            pair.binding_generation,
            pair.pre_instance_id.as_deref(),
            &identity.project_hash,
            &identity.daw_session_id,
            recording,
            latched_pre,
            comparison_audition_active,
            if location.watch_bound {
                runtime.watch_display.as_deref()
            } else {
                None
            },
            stable_generation.map(|_| &mut observation),
        ) {
            Ok(written) => written,
            Err(error) => {
                log::warn!("[IOThread POST] tick error: {}", error);
                false
            }
        };

        if let (true, Some(generation), Some(observed)) = (written, stable_generation, observation)
        {
            let pair = observed.pair.as_ref();
            // These values were cloned under the existing exact Commit; a replacement
            // discovered during IO is never allowed to label them.
            if latched_pre.still_attributes_to(observed.pair_generation, pair) {
                let delta = self.record_delta.resolve(
                    generation,
                    observed.delta,
                    self.meter_history.as_deref(),
                    runtime.record_sm.record_delta_boundary(generation),
                );
                if latched_pre.still_attributes_to(observed.pair_generation, pair) {
                    runtime.record_sm.publish_record_display_delta(
                        generation,
                        delta,
                        observed.pair,
                    );
                }
            }
        }

        written
    }
}
