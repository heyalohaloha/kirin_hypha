//! CUE/MATCH projection of an already validated, same-receipt Reference board.
//! NaN is the caller's explicit "no matching observation"; it is never a value.
use super::mix_display::{base64, Balance, Space, Spectrum};
use crate::reference_board_receipt::{
    BoardFact, BoardWindow, ReferenceBoardReceipt, ReferenceBoardRole,
};
use crate::spectrum::{SpectrumChannelMode, SpectrumScope, SPECTRUM_BAND_COUNT};
use crate::stereo_meter::{BalanceState, STEREO_FIELD_BINS, STEREO_FIELD_SIZE};
use serde::Serialize;

pub const MAX_REFERENCE_REVISION: u64 = 9_007_199_254_740_991;

pub struct ReferenceMeterInput<'a> {
    pub scope: u8,
    pub level: u8,
    pub side: u8,
    pub channels: u8,
    pub sample_rate_hz: u32,
    pub end_sample_exclusive: i64,
    pub lufs_s: f64,
    pub lufs_i: f64,
    pub true_peak: f64,
    pub psr: f64,
    pub crest: f64,
    pub vu: [f64; 2],
    pub correlation: f64,
    pub balance: f64,
    pub balance_state: u8,
    pub field_observations: u8,
    pub field: &'a [u8],
    pub mono_sum: [f64; 32],
    pub mono_below: f64,
    pub spectrum_scope: u8,
    pub spectrum_mode: u8,
    pub primary: &'a [f32],
    pub side_spectrum: &'a [f32],
}

#[derive(PartialEq, Serialize)]
pub struct ReferenceMeters {
    version: u8,
    pub(super) reference_revision: u64,
    scope: &'static str,
    level: &'static str,
    side: &'static str,
    channels: u8,
    sample_rate_hz: u32,
    end_sample_exclusive: i64,
    values: Values,
}

#[derive(PartialEq, Serialize)]
struct Values {
    lufs_s: Option<f64>,
    vu: Option<[Option<f64>; 2]>,
    space: Option<Space>,
    spectrum: Option<Spectrum>,
    lufs_i: Option<f64>,
    true_peak: Option<f64>,
    psr: Option<f64>,
    crest: Option<f64>,
}

fn scalar(value: f64, bounds: std::ops::RangeInclusive<f64>, scale: f64) -> Option<Option<f64>> {
    if value.is_nan() {
        return Some(None); // absent/unqualified window
    }
    if !bounds.contains(&value) {
        return None; // never encode infinities or out-of-contract values
    }
    let value = if scale == 0.0 {
        value
    } else {
        (value * scale).round() / scale
    };
    Some(Some(if value == 0.0 { 0.0 } else { value }))
}

fn value_at<'a, T>(value: &'a Option<BoardFact<T>>, end: &BoardWindow) -> Option<&'a T> {
    value
        .as_ref()
        .filter(|v| {
            v.window.identity == end.identity
                && v.window.host.end == end.host.end
                && v.window.mapped_source.end == end.mapped_source.end
                && v.window.sample_rate == end.sample_rate
                && v.window.layout == end.layout
                && v.window.filter_origin_host == end.filter_origin_host
        })
        .map(|v| &v.value)
}

impl ReferenceMeters {
    /// The caller proves this live CUE/MATCH receipt and its selected RLU
    /// revision. A-side comparability is separate; never assemble from older windows.
    pub fn from_board_receipt(
        revision: u64,
        receipt: &ReferenceBoardReceipt,
        end: BoardWindow,
    ) -> Option<Self> {
        if receipt.identity != end.identity || receipt.identity.role != ReferenceBoardRole::C {
            return None;
        }
        let unknown = f64::NAN;
        // Trusted board facts can legitimately be outside the Watch C wire
        // aperture (for example a VU observation below -150 dBFS).
        // Retain independent facts, but never clamp or invent a visible floor.
        let meter = |value: Option<f64>, limits: std::ops::RangeInclusive<f64>| {
            value
                .filter(|value| limits.contains(value))
                .unwrap_or(unknown)
        };
        let space =
            value_at(&receipt.space, &end).filter(|_| receipt.warmup.exact_100ms_cells >= 30);
        let mono = space.and_then(|space| value_at(&space.mono_sum, &end));
        let bins = value_at(&receipt.frequency, &end)
            .filter(|_| receipt.warmup.has_full_spectral_aperture);
        let density = space
            .and_then(|space| space.density.as_ref())
            .map_or(&[][..], |v| &v[..]);
        Self::new(
            revision,
            ReferenceMeterInput {
                scope: 1,
                level: 1,
                side: 2,
                channels: u8::try_from(end.layout.channel_count()).ok()?,
                sample_rate_hz: end.sample_rate,
                end_sample_exclusive: end.host.end,
                lufs_s: meter(value_at(&receipt.lufs_s, &end).copied(), -150.0..=60.0),
                lufs_i: if receipt.warmup.cue_sealed_at_exact_end {
                    meter(value_at(&receipt.lufs_i, &end).copied(), -150.0..=60.0)
                } else {
                    unknown
                },
                true_peak: meter(value_at(&receipt.true_peak, &end).copied(), -150.0..=60.0),
                psr: meter(value_at(&receipt.psr, &end).copied(), -150.0..=150.0),
                crest: meter(value_at(&receipt.crest, &end).copied(), 0.0..=150.0),
                vu: value_at(&receipt.vu, &end)
                    .filter(|_| receipt.warmup.exact_100ms_cells >= 3)
                    .copied()
                    .unwrap_or([None; 2])
                    .map(|v| meter(v, -150.0..=0.0)),
                correlation: space.and_then(|v| v.correlation).unwrap_or(unknown),
                balance: space.and_then(|v| v.balance_db).unwrap_or(unknown),
                balance_state: space.map_or(0, |v| match v.balance_state {
                    BalanceState::Unavailable => 0,
                    BalanceState::Numeric => 1,
                    BalanceState::LeftOnly => 2,
                    BalanceState::RightOnly => 3,
                }),
                field_observations: if density.is_empty() { 0 } else { 30 },
                field: density,
                mono_sum: mono.map_or([unknown; 32], |v| {
                    v.map(|band| band.map_or(unknown, f64::from))
                }),
                mono_below: mono
                    .and_then(|_| space.and_then(|v| v.mono_sum_approximate_below_hz))
                    .map_or(unknown, f64::from),
                spectrum_scope: bins.map_or(0, |frame| match frame.scope {
                    SpectrumScope::Full => 1,
                    SpectrumScope::Low => 2,
                }),
                spectrum_mode: bins.map_or(0, |frame| match frame.channel_mode {
                    SpectrumChannelMode::Lr => 1,
                    SpectrumChannelMode::Mid => 2,
                    SpectrumChannelMode::Side => 3,
                }),
                primary: bins.map_or(&[][..], |frame| &frame.dbfs[..]),
                side_spectrum: &[],
            },
        )
    }

    pub fn new(reference_revision: u64, input: ReferenceMeterInput<'_>) -> Option<Self> {
        if !(1..=MAX_REFERENCE_REVISION).contains(&reference_revision)
            || input.end_sample_exclusive.unsigned_abs() > MAX_REFERENCE_REVISION
            || input.scope != 1
            || input.level != 1
            || !(1..=2).contains(&input.channels)
            || !(8_000..=384_000).contains(&input.sample_rate_hz)
        {
            return None;
        }
        let side = match input.side {
            1 => "a",
            2 => "c",
            _ => return None,
        };
        let vu = [
            scalar(input.vu[0], -150.0..=60.0, 0.0)?,
            scalar(input.vu[1], -150.0..=60.0, 0.0)?,
        ];
        if input.channels == 1 && vu[1].is_some() {
            return None;
        }
        let spectrum = input.spectrum()?;
        let space = input.space()?;
        Some(Self {
            version: 1,
            reference_revision,
            scope: "cue",
            level: "matched",
            side,
            channels: input.channels,
            sample_rate_hz: input.sample_rate_hz,
            end_sample_exclusive: input.end_sample_exclusive,
            values: Values {
                lufs_s: scalar(input.lufs_s, -150.0..=60.0, 100.0)?,
                vu: vu.iter().any(Option::is_some).then_some(vu),
                space,
                spectrum,
                lufs_i: scalar(input.lufs_i, -150.0..=60.0, 100.0)?,
                true_peak: scalar(input.true_peak, -150.0..=60.0, 100.0)?,
                psr: scalar(input.psr, -150.0..=150.0, 100.0)?,
                crest: scalar(input.crest, 0.0..=150.0, 100.0)?,
            },
        })
    }
}

impl ReferenceMeterInput<'_> {
    fn space(&self) -> Option<Option<Space>> {
        let correlation = scalar(self.correlation, -1.0..=1.0, 100.0)?;
        let balance_db = scalar(self.balance, -150.0..=150.0, 100.0)?;
        let balance_state = match (self.balance_state, balance_db) {
            (0, None) => Balance::Unavailable,
            (1, Some(_)) => Balance::Numeric,
            (2, None) => Balance::LeftOnly,
            (3, None) => Balance::RightOnly,
            _ => return None,
        };
        if !matches!(self.field.len(), 0 | STEREO_FIELD_BINS)
            || self.field_observations > 30
            || self.field.is_empty() != (self.field_observations == 0)
        {
            return None;
        }
        let mut mono_sum_db = [None; 32];
        for (out, observed) in mono_sum_db.iter_mut().zip(self.mono_sum) {
            *out = scalar(observed, -150.0..=150.0, 10.0)?;
        }
        let mono_sum_approximate_below_hz = scalar(
            self.mono_below,
            f64::MIN_POSITIVE..=f64::from(self.sample_rate_hz) / 2.0,
            100.0,
        )?;
        let has_mono = mono_sum_db.iter().any(Option::is_some);
        if !has_mono && mono_sum_approximate_below_hz.is_some() {
            return None;
        }
        let present = correlation.is_some()
            || balance_state != Balance::Unavailable
            || !self.field.is_empty()
            || has_mono;
        if present && self.channels != 2 {
            return None;
        }
        Some(present.then(|| Space {
            correlation,
            balance_db,
            balance_state,
            field_size: STEREO_FIELD_SIZE,
            field_observations: self.field_observations,
            field: (!self.field.is_empty()).then(|| base64(self.field)),
            mono_sum_db,
            mono_sum_approximate_below_hz,
        }))
    }

    fn spectrum(&self) -> Option<Option<Spectrum>> {
        let valid = |bins: &[f32]| {
            matches!(bins.len(), 0 | SPECTRUM_BAND_COUNT)
                && bins
                    .iter()
                    .all(|v| v.is_nan() || (-150.0..=60.0).contains(v))
        };
        if self.spectrum_scope > 2
            || self.spectrum_mode > 4
            || !valid(self.primary)
            || !valid(self.side_spectrum)
            || (!self.side_spectrum.is_empty() && self.spectrum_mode != 4)
        {
            return None;
        }
        if self.spectrum_scope == 0 {
            return (self.primary.is_empty() && self.side_spectrum.is_empty()).then_some(None);
        }
        if self.spectrum_mode == 0 || (self.channels == 1 && self.spectrum_mode != 1) {
            return None;
        }
        if self.primary.is_empty()
            || (self.spectrum_mode == 4 && self.side_spectrum.is_empty())
            || self
                .primary
                .iter()
                .chain(self.side_spectrum)
                .any(|v| v.is_nan())
        {
            return Some(None); // no complete common aperture
        }
        Some(Some(Spectrum::from_reference_bands(
            self.sample_rate_hz,
            self.spectrum_scope,
            self.spectrum_mode,
            self.primary,
            self.side_spectrum,
        )?))
    }
}
