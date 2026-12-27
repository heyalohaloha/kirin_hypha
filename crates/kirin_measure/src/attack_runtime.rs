//! On-demand ATTACK DRUM ingress and isolated SuperFlux worker.
//!
//! The Audio Thread only copies samples and one descriptor into bounded SPSC rings. FFT planning,
//! window assembly, SuperFlux analysis, and history publication stay on the worker.

use std::cell::UnsafeCell;
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::atomic::{AtomicBool, AtomicI64, AtomicU64, AtomicU8, Ordering};
use std::sync::{Arc, Condvar, Mutex};

use rtrb::{Consumer, Producer, RingBuffer};

use crate::attack_perception::band::AttackBand;
use crate::{SuperFluxChannelMode, SuperFluxConfig, SuperFluxLayout};

#[path = "attack_runtime_assembler.rs"]
mod assembler;
#[path = "attack_band_results.rs"]
mod band_results;
#[path = "attack_band_worker.rs"]
mod band_worker;
#[path = "attack_bins.rs"]
mod bins;
#[path = "attack_detail.rs"]
mod detail;
#[path = "attack_observation_worker.rs"]
mod observation_worker;
#[path = "attack_pair.rs"]
mod pair;
#[path = "attack_peak.rs"]
mod peak;
#[path = "attack_band_semantics.rs"]
pub mod semantics;
#[path = "attack_sharpness.rs"]
mod sharpness;
#[path = "attack_single.rs"]
pub mod single;
#[path = "attack_single_worker.rs"]
mod single_worker;
#[path = "attack_snapshot.rs"]
pub mod snapshot;
#[path = "attack_runtime_state.rs"]
mod state;
#[path = "attack_runtime_worker.rs"]
mod worker;

pub use band_results::{AttackBandDetail, AttackBandResults, AttackPreBand, BandAnchor};
pub use pair::{AttackPairError, AttackPairEvent, AttackPairEventKind, AttackPairJoiner};
pub use state::{
    AttackAnchor, AttackDetailedEvent, AttackEvent, AttackEventShape, AttackHistory,
    AttackOdfFrame, AttackRuntimeStats, AttackWaveformPoint, ATTACK_EVENT_HISTORY_CAPACITY,
    ATTACK_ODF_HISTORY_CAPACITY, ATTACK_SHAPE_POINT_CAPACITY, ATTACK_WAVEFORM_HISTORY_CAPACITY,
};

const ATTACK_BLOCK_RING_CAPACITY: usize = 128;
const ATTACK_INGRESS_SECONDS: usize = 2;
const NO_PRESENTATION_POSITION: i64 = i64::MIN;

#[derive(Clone, Copy, Debug)]
struct AttackIngressBlock {
    frames: u32,
    channels: u8,
    presentation_start_samples: i64,
    generation: u64,
}

struct AttackConsumers {
    samples: Consumer<f32>,
    blocks: Consumer<AttackIngressBlock>,
    /// Worker-only cursor, retained if a panic interrupts an already-popped descriptor.
    current_samples_remaining: usize,
}

#[derive(Clone, Debug, Default)]
struct BandAnchorRequest {
    band: Option<AttackBand>,
    anchors: Vec<BandAnchor>,
}

#[cfg(test)]
#[path = "attack_runtime_receipt.rs"]
mod receipt;

pub struct AttackRuntime {
    #[cfg(test)]
    test_receipt: receipt::Receipt,
    sample_rate: u32,
    num_channels: usize,
    enabled: AtomicBool,
    shutdown: AtomicBool,
    generation: AtomicU64,
    latest_presentation_end: AtomicI64,
    sample_producer: UnsafeCell<Producer<f32>>,
    block_producer: UnsafeCell<Producer<AttackIngressBlock>>,
    consumers: Mutex<Option<AttackConsumers>>,
    #[cfg(not(test))]
    worker: Mutex<Option<std::thread::JoinHandle<AttackConsumers>>>,
    #[cfg(test)]
    worker: Mutex<Option<receipt::WorkerHandle>>,
    wake: (Mutex<()>, Condvar),
    history: Mutex<AttackHistory>,
    bins: Mutex<bins::AttackBins>,
    /// The chosen band's index, 0 for none. The worker owns the ring and measures; other threads
    /// only choose the band, ask for PRE onsets (POST) and read the published results.
    band: AtomicU8,
    band_anchors: Mutex<BandAnchorRequest>,
    band_anchor_revision: AtomicU64,
    band_results: Mutex<Arc<AttackBandResults>>,
    incarnation: [u8; 16],
    clock_policy: AtomicU64,
    observations: Mutex<Arc<snapshot::AttackObservationSnapshot>>,
    observation_anchors: Mutex<Vec<snapshot::AttackObservationAnchor>>,
    selected: Mutex<single::AttackSingleControl>,
    single_clock_origin: std::time::Instant,
    band_measurements: AtomicU64,
    band_ring_frames: AtomicU64,
    worker_running: AtomicBool,
    pushed_blocks: AtomicU64,
    dropped_blocks: AtomicU64,
    analyzed_frames: AtomicU64,
}

// SAFETY: one Audio Thread is the sole caller of `push_block_from_audio` and therefore the sole
// mutable accessor to both producers. The consumers belong to one worker. Other state is atomic or
// mutex-protected, and shutdown precedes destruction of the producers.
unsafe impl Sync for AttackRuntime {}

impl AttackRuntime {
    pub fn new(sample_rate: u32, num_channels: usize) -> Result<Arc<Self>, &'static str> {
        if !matches!(num_channels, 1 | 2) {
            return Err("ATTACK requires mono or stereo input");
        }
        let config = drum_config(num_channels);
        let _ = SuperFluxLayout::for_rate(sample_rate, config)?;
        let sample_capacity = (sample_rate as usize)
            .checked_mul(ATTACK_INGRESS_SECONDS)
            .and_then(|value| value.checked_mul(num_channels))
            .ok_or("ATTACK ingress capacity overflow")?;
        let (sample_producer, sample_consumer) = RingBuffer::new(sample_capacity);
        let (block_producer, block_consumer) = RingBuffer::new(ATTACK_BLOCK_RING_CAPACITY);
        Ok(Arc::new(Self {
            #[cfg(test)]
            test_receipt: receipt::Receipt::default(),
            sample_rate,
            num_channels,
            enabled: AtomicBool::new(false),
            shutdown: AtomicBool::new(false),
            generation: AtomicU64::new(1),
            latest_presentation_end: AtomicI64::new(NO_PRESENTATION_POSITION),
            sample_producer: UnsafeCell::new(sample_producer),
            block_producer: UnsafeCell::new(block_producer),
            consumers: Mutex::new(Some(AttackConsumers {
                samples: sample_consumer,
                blocks: block_consumer,
                current_samples_remaining: 0,
            })),
            worker: Mutex::new(None),
            wake: (Mutex::new(()), Condvar::new()),
            history: Mutex::new(AttackHistory::with_capacity()),
            bins: Mutex::new(bins::AttackBins::new(sample_rate, num_channels)),
            band: AtomicU8::new(0),
            band_anchors: Mutex::new(BandAnchorRequest::default()),
            band_anchor_revision: AtomicU64::new(0),
            band_results: Mutex::new(Arc::new(AttackBandResults::default())),
            incarnation: *uuid::Uuid::new_v4().as_bytes(),
            clock_policy: AtomicU64::new(1),
            observations: Mutex::new(Arc::new(snapshot::AttackObservationSnapshot::default())),
            observation_anchors: Mutex::new(Vec::new()),
            selected: Mutex::new(single::AttackSingleControl::default()),
            single_clock_origin: std::time::Instant::now(),
            band_measurements: AtomicU64::new(0),
            band_ring_frames: AtomicU64::new(0),
            worker_running: AtomicBool::new(false),
            pushed_blocks: AtomicU64::new(0),
            dropped_blocks: AtomicU64::new(0),
            analyzed_frames: AtomicU64::new(0),
        }))
    }

    pub fn set_enabled(self: &Arc<Self>, enabled: bool) -> bool {
        if self.shutdown.load(Ordering::Acquire) {
            return false;
        }
        let current = self.enabled.load(Ordering::Acquire);
        if current == enabled && (!enabled || self.worker_running.load(Ordering::Acquire)) {
            return true;
        }
        if enabled && !self.ensure_worker() {
            self.enabled.store(false, Ordering::Release);
            return false;
        }
        if self.enabled.swap(enabled, Ordering::AcqRel) != enabled {
            self.generation.fetch_add(1, Ordering::AcqRel);
            self.latest_presentation_end
                .store(NO_PRESENTATION_POSITION, Ordering::Release);
            if let Ok(mut history) = self.history.lock() {
                *history = AttackHistory::with_capacity();
            }
            if let Ok(mut bins) = self.bins.lock() {
                bins.clear();
            }
        }
        self.wake.1.notify_all();
        true
    }

    /// Choose the band DRUM shows, or none. The worker takes it up within one block: ALL frees
    /// its ring; another band keeps the ring and measures every kept hit again in that band.
    pub fn set_band(&self, band: Option<AttackBand>) {
        let index = band.map_or(0, AttackBand::index);
        if self.band.swap(index, Ordering::AcqRel) != index {
            self.wake.1.notify_all();
        }
    }

    pub fn band(&self) -> Option<AttackBand> {
        AttackBand::from_index(self.band.load(Ordering::Acquire))
    }

    /// The results the worker published last: this side's hits in the chosen band and, on POST,
    /// the PRE onsets it measured. Never waits on a measurement.
    pub fn band_results(&self) -> Arc<AttackBandResults> {
        match self.band_results.lock() {
            Ok(results) => Arc::clone(&results),
            Err(poisoned) => Arc::clone(&poisoned.into_inner()),
        }
    }

    /// POST only: the PRE onsets to measure in `band`, each over PRE's tail. The worker measures
    /// each once; asking again for the same onsets costs nothing.
    pub fn request_band_anchors(&self, band: Option<AttackBand>, anchors: Vec<BandAnchor>) {
        let mut request = match self.band_anchors.lock() {
            Ok(request) => request,
            Err(poisoned) => poisoned.into_inner(),
        };
        if request.band == band && request.anchors == anchors {
            return;
        }
        *request = BandAnchorRequest { band, anchors };
        self.band_anchor_revision.fetch_add(1, Ordering::AcqRel);
    }

    pub fn is_enabled(&self) -> bool {
        self.enabled.load(Ordering::Acquire)
    }

    pub fn sample_rate(&self) -> u32 {
        self.sample_rate
    }

    pub fn num_channels(&self) -> usize {
        self.num_channels
    }

    /// Audio Thread only. No allocation, lock, sleep, I/O, FFT, or signal modification.
    pub fn push_block_from_audio(
        &self,
        interleaved: &[f32],
        num_channels: usize,
        presentation_start_samples: Option<i64>,
    ) -> bool {
        if !self.enabled.load(Ordering::Relaxed) {
            return false;
        }
        let Some(start) = presentation_start_samples else {
            self.note_drop();
            return false;
        };
        if num_channels != self.num_channels
            || interleaved.is_empty()
            || !interleaved.len().is_multiple_of(num_channels)
        {
            self.note_drop();
            return false;
        }
        let frames = interleaved.len() / num_channels;
        let Ok(frames_u32) = u32::try_from(frames) else {
            self.note_drop();
            return false;
        };
        let Some(end) = start.checked_add(frames as i64) else {
            self.note_drop();
            return false;
        };
        // SAFETY: see the sole-producer Sync contract above.
        let samples = unsafe { &mut *self.sample_producer.get() };
        // SAFETY: same sole-producer contract.
        let blocks = unsafe { &mut *self.block_producer.get() };
        if samples.slots() < interleaved.len() || blocks.slots() == 0 {
            self.note_drop();
            return false;
        }
        let previous_end = self.latest_presentation_end.load(Ordering::Acquire);
        let generation = if previous_end != NO_PRESENTATION_POSITION && previous_end != start {
            self.generation.fetch_add(1, Ordering::AcqRel) + 1
        } else {
            self.generation.load(Ordering::Acquire)
        };
        for sample in interleaved {
            let _ = samples.push(*sample);
        }
        let _ = blocks.push(AttackIngressBlock {
            frames: frames_u32,
            channels: num_channels as u8,
            presentation_start_samples: start,
            generation,
        });
        self.latest_presentation_end.store(end, Ordering::Release);
        self.pushed_blocks.fetch_add(1, Ordering::Relaxed);
        true
    }

    pub fn try_history(&self) -> Option<AttackHistory> {
        self.history.try_lock().ok().map(|history| history.clone())
    }

    /// POST measured at PRE onsets: the same content-grid windows the PRE details used, read from
    /// this runtime's retained bins. A complete PRE detail gives a complete POST detail once these
    /// bins are final, and only the head until then. Anchors outside the bins, or from another
    /// run, give no detail.
    pub fn details_at(&self, anchors: &[AttackAnchor]) -> Vec<AttackDetailedEvent> {
        let bins = match self.bins.lock() {
            Ok(bins) => bins,
            Err(poisoned) => poisoned.into_inner(),
        };
        anchors
            .iter()
            .filter_map(|anchor| {
                let (features, shape) = anchor
                    .body_end_sample
                    .and_then(|body_end| bins.measure(anchor.event, Some(body_end)))
                    .or_else(|| bins.measure(anchor.event, None))?;
                let detail = AttackDetailedEvent {
                    event: anchor.event,
                    features,
                    shape,
                };
                detail.has_valid_layout().then_some(detail)
            })
            .collect()
    }

    pub fn latest_presentation_end(&self) -> Option<i64> {
        let value = self.latest_presentation_end.load(Ordering::Acquire);
        (value != NO_PRESENTATION_POSITION).then_some(value)
    }

    pub fn stats(&self) -> AttackRuntimeStats {
        AttackRuntimeStats {
            enabled: self.enabled.load(Ordering::Acquire),
            worker_running: self.worker_running.load(Ordering::Acquire),
            channels: self.num_channels as u8,
            pushed_blocks: self.pushed_blocks.load(Ordering::Relaxed),
            dropped_blocks: self.dropped_blocks.load(Ordering::Relaxed),
            analyzed_frames: self.analyzed_frames.load(Ordering::Relaxed),
            band_measurements: self.band_measurements.load(Ordering::Relaxed),
            band_ring_frames: self.band_ring_frames.load(Ordering::Acquire),
        }
    }

    pub fn shutdown_and_join(&self) {
        self.enabled.store(false, Ordering::Release);
        self.shutdown.store(true, Ordering::Release);
        self.wake.1.notify_all();
        if let Ok(mut worker) = self.worker.lock() {
            if let Some(handle) = worker.take() {
                let _ = handle.join();
            }
        }
    }

    fn note_drop(&self) {
        self.dropped_blocks.fetch_add(1, Ordering::Relaxed);
        self.generation.fetch_add(1, Ordering::AcqRel);
    }

    fn ensure_worker(self: &Arc<Self>) -> bool {
        let Ok(mut worker_slot) = self.worker.lock() else {
            return false;
        };
        if worker_slot.as_ref().is_some_and(|w| !w.is_finished()) {
            return true;
        }
        if let Some(finished) = worker_slot.take() {
            self.generation.fetch_add(1, Ordering::AcqRel);
            self.latest_presentation_end
                .store(NO_PRESENTATION_POSITION, Ordering::Release);
            if let Ok(consumers) = finished.join() {
                if let Ok(mut slot) = self.consumers.lock() {
                    *slot = Some(consumers);
                }
            }
        }
        let Some(mut consumers) = self
            .consumers
            .lock()
            .ok()
            .and_then(|mut consumers| consumers.take())
        else {
            return false;
        };
        let runtime = Arc::clone(self);
        match crate::engine::denormal_flush::spawn_named_measurement_thread(
            "kirin-hypha-attack",
            move || {
                runtime.worker_running.store(true, Ordering::Release);
                let _ = catch_unwind(AssertUnwindSafe(|| runtime.run_worker(&mut consumers)));
                runtime.worker_running.store(false, Ordering::Release);
                consumers
            },
        ) {
            Ok(worker) => {
                #[cfg(test)]
                let worker = receipt::WorkerHandle::Running(worker);
                *worker_slot = Some(worker);
                true
            }
            Err(_) => false,
        }
    }
}

pub(super) const fn drum_config(channels: usize) -> SuperFluxConfig {
    SuperFluxConfig::new(2_048, 12, 0, -50, SuperFluxChannelMode::Lr, channels)
}

/// Runs the exact ATTACK DRUM front end and causal peak decision on a mono buffer.
///
/// This allocates and is intended only for offline regression diagnostics. The VST Audio Thread
/// continues to use [`AttackRuntime::push_block_from_audio`].
#[doc(hidden)]
pub fn analyze_drum_attacks_mono_offline(
    samples: &[f32],
    sample_rate: u32,
) -> Result<Vec<AttackEvent>, &'static str> {
    analyze_drum_attacks_interleaved_offline(samples, sample_rate, 1)
}

/// Offline ATTACK DRUM analysis for interleaved mono or stereo source audio.
#[doc(hidden)]
pub fn analyze_drum_attacks_interleaved_offline(
    samples: &[f32],
    sample_rate: u32,
    channels: usize,
) -> Result<Vec<AttackEvent>, &'static str> {
    if samples.is_empty() {
        return Err("offline ATTACK input is empty");
    }
    if !matches!(channels, 1 | 2) || !samples.len().is_multiple_of(channels) {
        return Err("offline ATTACK input requires interleaved mono or stereo frames");
    }
    if samples.iter().any(|sample| !sample.is_finite()) {
        return Err("offline ATTACK input contains a non-finite sample");
    }
    let analyzer = crate::SuperFluxAnalyzer::new(sample_rate, drum_config(channels))?;
    let layout = analyzer.layout();
    let tail_samples = layout
        .window_samples
        .checked_add((sample_rate as usize * 30_000).div_ceil(1_000_000))
        .and_then(|value| value.checked_add(layout.hop_samples * 2))
        .ok_or("offline ATTACK tail length overflow")?;
    let source_frames = samples.len() / channels;
    let source_end =
        i64::try_from(source_frames).map_err(|_| "offline ATTACK input is too long")?;
    let mut assembler = assembler::AttackAssembler::new(analyzer, channels);
    let mut peak_picker = peak::AttackPeakPicker::new();
    let mut events = Vec::new();
    if !assembler.begin_block(0, 1) {
        return Err("offline ATTACK could not start at source origin");
    }
    for input in samples
        .chunks_exact(channels)
        .map(|frame| (frame[0], frame.get(1).copied()))
        .chain(std::iter::repeat_n(
            (0.0, (channels == 2).then_some(0.0)),
            tail_samples,
        ))
    {
        if let Some(frame) = assembler.push_frame(input.0, input.1) {
            if let Some(event) = peak_picker.push(frame) {
                if (0..source_end).contains(&event.event_sample) {
                    events.push(event);
                }
            }
        }
    }
    Ok(events)
}

impl Drop for AttackRuntime {
    fn drop(&mut self) {
        self.enabled.store(false, Ordering::Release);
        self.shutdown.store(true, Ordering::Release);
        self.wake.1.notify_all();
    }
}

#[cfg(test)]
#[path = "attack_runtime_tests.rs"]
mod tests;
