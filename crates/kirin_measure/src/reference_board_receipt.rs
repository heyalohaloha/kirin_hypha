//! Typed, local Reference observations. A missing value is never reconstructed.
use crate::channel_layout::ChannelLayout;
use crate::mono_sum::MonoSumBands;
use crate::spectrum::{SpectrumChannelMode, SpectrumFrame, SpectrumScope};
use crate::stereo_meter::{BalanceState, STEREO_FIELD_BINS};
use crate::CaptureClockSource;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct BoardConfig {
    pub sample_rate: u32,
    pub layout: ChannelLayout,
    pub spectrum_scope: SpectrumScope,
    pub spectrum_mode: SpectrumChannelMode,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct SampleRange {
    pub start: i64,
    pub end: i64,
}

impl SampleRange {
    pub(crate) fn frames(self) -> Option<u64> {
        u64::try_from(self.end.checked_sub(self.start)?)
            .ok()
            .filter(|frames| *frames > 0)
    }
}

/// Only fields that describe the common presentation clock, not the X source.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct BoardClock {
    pub owner: u64,
    pub clock_id: u64,
    pub timeline_epoch: u64,
    pub kind: CaptureClockSource,
}

/// C and V use one chain, replaced when this identity changes.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ReferenceBoardRole {
    C,
    V,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct BoardIdentity {
    pub clock: BoardClock,
    pub generation: u64,
    pub role: ReferenceBoardRole,
    pub selection: u64,
    pub mapping: u64,
    /// Must certify a single, already-applied, finite MATCH gain.
    pub gain_epoch: u64,
}

impl BoardIdentity {
    pub(crate) fn valid(self) -> bool {
        self.clock.owner != 0
            && self.clock.clock_id != 0
            && self.clock.timeline_epoch != 0
            && self.clock.kind != CaptureClockSource::Unknown
            && self.generation != 0
            && self.selection != 0
            && self.mapping != 0
            && self.gain_epoch != 0
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct BoardInterval {
    pub identity: BoardIdentity,
    /// Strictly increasing in the owner stream, even across resets.
    pub sequence: u64,
    pub sample_rate: u32,
    pub layout: ChannelLayout,
    pub host: SampleRange,
    /// Observed source cursor on the post-conversion *host-rate* grid. This
    /// is not a native file sample index. The two ranges retain separate origins.
    pub mapped_source: SampleRange,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum BoardMetric {
    Vu,
    LufsS,
    TruePeak,
    Psr,
    Crest,
    Freq(SpectrumScope, SpectrumChannelMode),
    LufsI,
    Space,
    MonoSum,
}

/// This cannot confer authority on A or generate a common time axis by itself.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct BoardWindow {
    pub identity: BoardIdentity,
    pub host: SampleRange,
    pub mapped_source: SampleRange,
    pub sample_rate: u32,
    pub layout: ChannelLayout,
    pub metric: BoardMetric,
    pub filter_origin_host: i64,
}

/// Only a distinct, qualified A observation may supply this value.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct AWindowProof {
    pub clock: BoardClock,
    pub host: SampleRange,
    pub sample_rate: u32,
    pub layout: ChannelLayout,
    pub metric: BoardMetric,
    pub filter_origin_host: i64,
    pub ready: bool,
}

impl BoardWindow {
    pub fn matches_a(&self, other: &AWindowProof) -> bool {
        other.ready
            && self.identity.clock == other.clock
            && self.host == other.host
            && self.sample_rate == other.sample_rate
            && self.layout == other.layout
            && self.metric == other.metric
            && self.filter_origin_host == other.filter_origin_host
    }
}

#[derive(Clone, Debug)]
pub struct BoardFact<T> {
    pub window: BoardWindow,
    pub value: T,
}

#[derive(Clone, Copy, Debug)]
pub struct BoardWarmup {
    pub observed_frames: u64,
    pub exact_100ms_cells: u8,
    pub has_full_spectral_aperture: bool,
    pub cue_sealed_at_exact_end: bool,
}

#[derive(Clone, Debug)]
pub struct BoardSpace {
    pub correlation: Option<f64>,
    pub balance_db: Option<f64>,
    pub balance_state: BalanceState,
    pub density: Option<[u8; STEREO_FIELD_BINS]>,
    pub mono_sum: Option<BoardFact<MonoSumBands>>,
    pub mono_sum_approximate_below_hz: Option<f32>,
}

#[derive(Clone, Debug)]
pub struct ReferenceBoardReceipt {
    pub identity: BoardIdentity,
    pub sequence: u64,
    pub warmup: BoardWarmup,
    /// Raw calibrated sine dBFS; display applies its 0 VU reference separately.
    pub vu: Option<BoardFact<[Option<f64>; 2]>>,
    pub lufs_s: Option<BoardFact<f64>>,
    pub true_peak: Option<BoardFact<f64>>,
    pub psr: Option<BoardFact<f64>>,
    pub crest: Option<BoardFact<f64>>,
    pub frequency: Option<BoardFact<SpectrumFrame>>,
    pub lufs_i: Option<BoardFact<f64>>,
    pub space: Option<BoardFact<BoardSpace>>,
}

impl ReferenceBoardReceipt {
    /// Stable bit order: VU, LUFS-S, TP, PSR, Crest, FREQ, LUFS-I, SPACE.
    pub fn valid_bits(&self) -> u8 {
        let fields = [
            self.vu.is_some(),
            self.lufs_s.is_some(),
            self.true_peak.is_some(),
            self.psr.is_some(),
            self.crest.is_some(),
            self.frequency.is_some(),
            self.lufs_i.is_some(),
            self.space.is_some(),
        ];
        fields
            .iter()
            .enumerate()
            .fold(0, |mask, (bit, valid)| mask | (u8::from(*valid) << bit))
    }
}
