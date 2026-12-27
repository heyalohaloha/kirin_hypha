//! Compare-and-update of an exact PRE locator, restricted to the non-audio Watch worker.
use crate::{io_thread_post::PairBindingGenerationFn, DeltaResult, LatchedPre, RecordDisplayPair};
use std::sync::{Mutex, RwLock};

#[derive(Clone, Copy)]
struct Read<'a> {
    name: &'a RwLock<String>,
    generation: &'a PairBindingGenerationFn,
    expected_name: &'a str,
    expected_generation: u64,
    expected_pre: Option<&'a str>,
    metadata: Option<(&'a RwLock<f64>, f64, Option<&'a str>)>,
}

#[derive(Clone, Copy)]
pub(in crate::io_thread_post) struct WatchLatch<'a> {
    pub(in crate::io_thread_post) source: &'a Mutex<Option<LatchedPre>>,
    frozen: Option<Read<'a>>,
}

impl<'a> WatchLatch<'a> {
    pub(in crate::io_thread_post) fn new(
        source: &'a Mutex<Option<LatchedPre>>,
        name: &'a RwLock<String>,
        generation: &'a PairBindingGenerationFn,
        expected_generation: u64,
        expected_name: &'a str,
        expected_pre: Option<&'a str>,
    ) -> Self {
        Self {
            source,
            frozen: Some(Read {
                name,
                generation,
                expected_name,
                expected_generation,
                expected_pre,
                metadata: None,
            }),
        }
    }

    pub(in crate::io_thread_post) fn with_observation_metadata(
        mut self,
        project: Option<&'a str>,
        clock: &'a RwLock<f64>,
        expected: f64,
    ) -> Self {
        if let Some(frozen) = self.frozen.as_mut() {
            frozen.metadata = Some((clock, expected, project));
        }
        self
    }

    fn current<T>(&self, apply: impl FnOnce(&mut Option<LatchedPre>) -> Option<T>) -> Option<T> {
        // UI transitions hold the same desired-name write lock through the latch write and
        // generation change. The old IO observation may not hold these guards across discovery/IO.
        let name = self
            .frozen
            .as_ref()
            .map(|f| f.name.try_read())
            .transpose()
            .ok()?;
        let mut slot = self.source.try_lock().ok()?;
        if let Some((frozen, name)) = self.frozen.as_ref().zip(name.as_ref()) {
            if name.as_str() != frozen.expected_name
                || (frozen.generation)() != frozen.expected_generation
            {
                return None;
            }
            if let Some((clock, expected, project)) = frozen.metadata {
                let claim = crate::pair_claim_index::read_pair_claimed_at(clock)?;
                let current = if name.is_empty() && slot.is_none() {
                    0.0
                } else {
                    claim
                };
                let actual_project = slot
                    .as_ref()
                    .and_then(|pre| pre.project_dir.file_name()?.to_str());
                if current.to_bits() != expected.to_bits()
                    || (frozen.expected_pre.is_some() && project != actual_project)
                {
                    return None;
                }
                return apply(&mut slot);
            }
        }
        apply(&mut slot)
    }

    // Recheck only the Record display receipt. Does not alter the selection.
    pub(in crate::io_thread_post) fn still_attributes_to(
        &self,
        generation: u64,
        pair: Option<&RecordDisplayPair>,
    ) -> bool {
        self.frozen
            .as_ref()
            .is_some_and(|f| f.expected_generation == generation)
            && self
                .current(|slot| match (slot.as_ref(), pair) {
                    (Some(pre), Some(pair))
                        if pre.instance_id == pair.pre_instance_id
                            && pre.project_dir.file_name().and_then(|name| name.to_str())
                                == Some(pair.project_hash.as_str()) =>
                    {
                        Some(())
                    }
                    (None, None) => Some(()),
                    _ => None,
                })
                .is_some()
    }

    pub(super) fn may_publish(&self, serialized_pre: &str) -> bool {
        self.current(|slot| {
            let id = slot
                .as_ref()
                .map(|pre| pre.instance_id.as_str())
                .unwrap_or_default();
            (id == serialized_pre).then_some(())
        })
        .is_some()
    }

    pub(super) fn initial(&self) -> Option<Option<LatchedPre>> {
        self.current(|slot| {
            let pre = slot.as_ref().map(|pre| pre.instance_id.as_str());
            self.frozen
                .as_ref()
                .is_none_or(|f| pre == f.expected_pre)
                .then(|| slot.clone())
        })
    }

    /// Commit only a local measurement derived under this already-selected latch.
    /// Keep the checks of current() and do not keep the locks over file output.
    pub(super) fn commit_local_observation<T>(
        &self,
        can_include_first_latch: bool,
        apply: impl FnOnce(Option<&LatchedPre>) -> T,
    ) -> Option<T> {
        self.current(|slot| {
            let pre = slot.as_ref().map(|pre| pre.instance_id.as_str());
            self.frozen
                .as_ref()
                .is_none_or(|f| {
                    pre == f.expected_pre || (can_include_first_latch && f.expected_pre.is_none())
                })
                .then(|| apply(slot.as_ref()))
        })
    }

    pub(super) fn replace(&self, read: Option<&LatchedPre>, next: Option<LatchedPre>) -> bool {
        self.current(|slot| {
            let same = match (slot.as_ref(), read) {
                (None, None) => true,
                (Some(a), Some(b)) => {
                    a.name == b.name
                        && a.instance_id == b.instance_id
                        && a.project_dir == b.project_dir
                        && a.pre_json == b.pre_json
                        && a.daw_session_id == b.daw_session_id
                        && a.host_process_id == b.host_process_id
                        && a.readiness == b.readiness
                }
                _ => false,
            };
            if !same {
                return None;
            }
            *slot = next;
            Some(())
        })
        .is_some()
    }
}

#[cfg(test)]
impl<'a> From<&'a Mutex<Option<LatchedPre>>> for WatchLatch<'a> {
    fn from(source: &'a Mutex<Option<LatchedPre>>) -> Self {
        Self {
            source,
            frozen: None,
        }
    }
}

#[cfg(test)]
#[path = "io_thread_post_tick_latch_tests.rs"]
mod tests;
pub(in crate::io_thread_post) struct RecordDeltaObservation {
    pub(in crate::io_thread_post) delta: DeltaResult,
    pub(in crate::io_thread_post) pair: Option<RecordDisplayPair>,
    pub(in crate::io_thread_post) pair_generation: u64,
}

impl RecordDeltaObservation {
    pub(super) fn capture(
        sink: Option<&mut Option<Self>>,
        value: &DeltaResult,
        exact_pre: Option<&LatchedPre>,
        pair_generation: u64,
    ) {
        if let Some(sink) = sink {
            *sink = Some(Self {
                delta: value.clone(),
                pair: exact_pre.and_then(|pre| {
                    let project_hash = pre.project_dir.file_name()?.to_str()?;
                    Some(RecordDisplayPair {
                        project_hash: project_hash.to_owned(),
                        pre_instance_id: pre.instance_id.clone(),
                        binding_generation: pair_generation,
                    })
                }),
                pair_generation,
            });
        }
    }
}
