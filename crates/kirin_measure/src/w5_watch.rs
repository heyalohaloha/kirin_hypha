//! Identities for ordinary Watch. Sample ranges are half open.
#[cfg(test)]
#[path = "w5_pcm_contradiction.rs"]
mod candidate_pcm_contradiction;
#[path = "w5_ingress.rs"]
pub mod ingress;
#[path = "w5_meter_window.rs"]
pub mod meter_window;
#[path = "w5_pcm_shape_seal.rs"]
pub(crate) mod pcm_shape_seal;
#[repr(C)]
#[derive(Clone, Copy, Default, PartialEq, Eq)]
pub struct W5Binding {
    pub host_incarnation: [u64; 2],
    pub binding_revision: u64,
    pub pre_owner: [u64; 2],
    pub post_owner: [u64; 2],
    pub claim: u64,
    pub rate: u32,
    pub channels: u32,
    pub pre_floor: u64,
}

impl W5Binding {
    pub fn admits(&self, current: &Self, owner: [u64; 2], serial: u64) -> bool {
        self == current && self.pre_owner == owner && serial > self.pre_floor
    }
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct W5PreCoverage {
    pub owner: [u64; 2],
    pub generation: u64,
    pub first_serial: u64,
    pub last_serial: u64,
    pub start: i64,
    pub end: i64,
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct W5PreInterval {
    pub generation: u64,
    pub serial: u64,
    pub floor_generation: u64,
    pub floor_end: i64,
    pub start: i64,
    pub end: i64,
}

impl W5PreCoverage {
    /// Proves the entire half-open processing span, not a project-position or K match alone.
    pub fn covers(&self, selected: &W5Binding, requested: &W5PreInterval) -> bool {
        self.owner == selected.pre_owner
            && !self.owner.contains(&0)
            && self.generation != 0
            && self.generation == requested.generation
            && self.first_serial != 0
            && self.first_serial <= self.last_serial
            && self.last_serial == requested.serial
            && self.last_serial > selected.pre_floor
            && (self.first_serial > selected.pre_floor
                || (requested.floor_generation == self.generation
                    && requested.start >= requested.floor_end))
            && self.start <= requested.start
            && requested.start < requested.end
            && requested.end <= self.end
    }
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct AcceptedWatchRange {
    pub ring_incarnation: u64,
    pub first_sample: u64,
    pub end_sample: u64,
    pub capture_epoch: u64,
    pub callback_id: u64,
}

pub struct WatchCommit<'a>(Option<rtrb::chunks::WriteChunkUninit<'a, f32>>);

impl WatchCommit<'_> {
    pub fn publish(&mut self) {
        if let Some(chunk) = self.0.take() {
            // Every element in both slices was initialized before finish was invoked.
            unsafe { chunk.commit_all() };
        }
    }
}

pub fn with_watch_reservation(
    producer: &mut rtrb::Producer<f32>,
    samples: &[f32],
    finish: impl FnOnce(&mut WatchCommit<'_>),
) -> bool {
    let Ok(mut chunk) = producer.write_chunk_uninit(samples.len()) else {
        return false;
    };
    let (head, tail) = chunk.as_mut_slices();
    let (a, b) = samples.split_at(head.len());
    for (dst, src) in head.iter_mut().zip(a).chain(tail.iter_mut().zip(b)) {
        dst.write(*src);
    }
    let mut commit = WatchCommit(Some(chunk));
    finish(&mut commit);
    commit.publish();
    true
}

#[cfg(test)]
#[test]
fn w5_watch_commit_orders_receipt_before_pcm() {
    let (mut tx, mut rx) = rtrb::RingBuffer::new(4);
    let (mut evidence, mut receipts) = rtrb::RingBuffer::new(1);
    let samples = [1.0, -0.0, -3.0];
    for admitted in [true, false] {
        assert!(with_watch_reservation(&mut tx, &samples, |commit| {
            assert_eq!(rx.slots(), 0);
            assert_eq!(evidence.push(7).is_ok(), admitted);
            commit.publish();
            assert_eq!(rx.slots(), samples.len());
        }));
        assert!(!with_watch_reservation(&mut tx, &samples, |_| panic!(
            "no reservation"
        )));
        for value in samples {
            assert_eq!(rx.pop().unwrap().to_bits(), value.to_bits());
        }
    }
    assert_eq!(receipts.pop(), Ok(7));
    assert!(receipts.pop().is_err());
}

#[cfg(test)]
#[test]
fn w5_binding_rejects_reselection_and_old_owner() {
    let first = W5Binding {
        host_incarnation: [4, 5],
        binding_revision: 1,
        pre_owner: [11, 12],
        post_owner: [13, 14],
        claim: 1,
        rate: 48000,
        channels: 2,
        pre_floor: 23,
    };
    let next = W5Binding {
        binding_revision: 2,
        pre_floor: 25,
        ..first
    };
    assert!(!first.admits(&next, [11, 12], 26));
    assert!(!next.admits(&next, [11, 99], 26));
    assert!(!next.admits(&next, [11, 12], 25));
    assert!(next.admits(&next, [11, 12], 26));
}

#[cfg(test)]
#[test]
fn w5_post_requires_one_accepted_pre_interval() {
    let selected = W5Binding {
        pre_owner: [1, 2],
        pre_floor: 14,
        ..W5Binding::default()
    };
    let covered = W5PreCoverage {
        owner: selected.pre_owner,
        generation: 3,
        first_serial: 10,
        last_serial: 20,
        start: 512,
        end: 4096,
    };
    // The POST block has its own grid. Both endpoints still fall within the same PRE span,
    // strictly beyond the last PRE frame already observed at selection.
    let block = W5PreInterval {
        generation: 3,
        serial: 20,
        floor_generation: 3,
        floor_end: 1900,
        start: 1936,
        end: 2193,
    };
    assert!(covered.covers(&selected, &block));
    for bad in [
        W5PreInterval {
            start: 1899,
            ..block
        },
        W5PreInterval { end: 4097, ..block },
        W5PreInterval {
            end: block.start,
            ..block
        },
        W5PreInterval {
            serial: 18,
            ..block
        },
        W5PreInterval {
            generation: 4,
            ..block
        },
        W5PreInterval {
            floor_generation: 0,
            ..block
        },
    ] {
        assert!(!covered.covers(&selected, &bad));
    }
    assert!(!W5PreCoverage {
        owner: [1, 9],
        ..covered
    }
    .covers(&selected, &block));
    assert!(!W5PreCoverage {
        start: 1937,
        first_serial: 16,
        ..covered
    }
    .covers(&selected, &block));
    let after_break = W5PreCoverage {
        first_serial: 16,
        ..covered
    };
    assert!(after_break.covers(
        &selected,
        &W5PreInterval {
            floor_generation: 0,
            ..block
        },
    ));
}
