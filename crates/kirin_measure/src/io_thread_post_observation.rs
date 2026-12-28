//! One ordered POST observation cycle over four explicit responsibility owners.

use std::sync::atomic::Ordering;
use std::time::Instant;

use super::analysis::{PostAnalysisBinding, PostAnalysisEndpoints};

#[path = "io_thread_post_observation_pair.rs"]
mod pair;
#[path = "io_thread_post_observation_runtime.rs"]
mod runtime;
#[path = "io_thread_post_observation_snapshot.rs"]
mod snapshot;

use pair::PostPairObservation;
use snapshot::{PostCycle, PostSnapshotPublisher};

pub(super) use pair::PostPairObservationDeps;
pub(super) use runtime::PostObservationRuntime;

pub(super) struct PostObservationTick {
    pub(super) project_hash: String,
    pub(super) instance_id: String,
    pub(super) pair_pre_name: String,
}

pub(super) struct PostObservation {
    pulse: Option<std::sync::Arc<crate::watch_link::WatchPulse>>,
    runtime: PostObservationRuntime,
    pair: PostPairObservation,
    snapshot: PostSnapshotPublisher,
    analysis: PostAnalysisEndpoints,
}

impl PostObservation {
    pub(super) fn new(
        runtime: PostObservationRuntime,
        pair: PostPairObservationDeps,
        analysis: PostAnalysisEndpoints,
        now: Instant,
    ) -> Self {
        let snapshot = PostSnapshotPublisher::new(analysis.meter_history());
        runtime.prepare_startup(snapshot.kirin_root());
        Self {
            pulse: runtime.watch_display.as_ref().map(|d| d.bind_pulse()),
            runtime,
            pair: PostPairObservation::new(pair, now),
            snapshot,
            analysis,
        }
    }

    pub(super) fn service(&mut self) -> PostObservationTick {
        self.service_at(Instant::now())
    }

    // The ordinary cycle's rest; an edge of the live VU is written inside it.
    pub(super) fn wait_with_watch(
        &mut self,
        budget: std::time::Duration,
        shutdown: &std::sync::atomic::AtomicBool,
    ) -> u32 {
        let pulse = self.pulse.clone();
        crate::watch_link::WatchPulse::wait(pulse.as_deref(), budget, shutdown, || {
            self.publish_watch();
        })
    }

    fn publish_watch(&mut self) {
        // No self-check, claim, analysis or Record timer
        // runs on this edge. The same IO owner still verifies the current latch.
        let identity = self.runtime.identity_snapshot();
        let Some(pair) = self.pair.current_for_watch() else {
            return;
        };
        let location = self.snapshot.prepare(&identity);
        if location.watch_bound {
            self.snapshot.publish(
                &location,
                &self.runtime,
                &identity,
                &pair,
                self.pair.watch_latch(&pair),
                PostCycle::Watch,
            );
        }
    }

    fn service_at(&mut self, cycle_now: Instant) -> PostObservationTick {
        let identity = self.runtime.identity_snapshot();
        let comparison_audition_active = self
            .runtime
            .comparison_audition_active
            .load(Ordering::Acquire);
        self.pair
            .refresh_reservation(cycle_now, &self.runtime, &identity);
        let location = self.snapshot.prepare(&identity);
        let Some(pair) = self.pair.observe_binding(
            cycle_now,
            self.snapshot.kirin_root(),
            &self.runtime,
            &identity,
        ) else {
            return PostObservationTick {
                project_hash: identity.project_hash,
                instance_id: identity.instance_id,
                pair_pre_name: self.pair.name_for_record_lifecycle(),
            };
        };
        let snapshot_written = self.snapshot.publish(
            &location,
            &self.runtime,
            &identity,
            &pair,
            self.pair.watch_latch(&pair),
            PostCycle::Ordinary {
                comparison_audition_active,
            },
        );
        if self.pair.binding_is_current(&pair) {
            self.analysis.service(
                self.pair.latched_pre(),
                PostAnalysisBinding {
                    project_hash: &identity.project_hash,
                    post_instance_id: &identity.instance_id,
                    pair_pre_name: &pair.name,
                    paired_pre_instance_id: pair.pre_instance_id.as_deref(),
                    pair_owner_id: self.pair.owner_id(),
                    generation: pair.binding_generation,
                    claimed_at: pair.claimed_at,
                },
                comparison_audition_active,
            );
        }
        self.pair.publish_claim(
            self.snapshot.kirin_root(),
            &location.instance_dir,
            &pair,
            snapshot_written,
            &identity,
        );

        PostObservationTick {
            project_hash: identity.project_hash,
            instance_id: identity.instance_id,
            pair_pre_name: pair.name,
        }
    }
}

#[cfg(test)]
#[path = "io_thread_post_observation_tests.rs"]
mod tests;

#[cfg(test)]
#[path = "io_thread_post_dispatch_tests.rs"]
mod dispatch_tests;
