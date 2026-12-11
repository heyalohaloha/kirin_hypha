//! Validated Version group fragments; unpublished until the whole group agrees.
use super::{reference_balance_encoding as encode, reference_meters::MAX_REFERENCE_REVISION};
use serde::Serialize;
use std::collections::BTreeMap;

const MAX_PART_BYTES: usize = 12_288;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize)]
pub struct VersionRange {
    pub start_sample: i64,
    pub end_sample_exclusive: i64,
    pub rate_hz: u32,
}
impl VersionRange {
    fn valid(self) -> bool {
        0 <= self.start_sample
            && self.start_sample < self.end_sample_exclusive
            && self.end_sample_exclusive as u64 <= MAX_REFERENCE_REVISION
            && (8_000..=384_000).contains(&self.rate_hz)
    }
}

pub struct VersionPairInput {
    pub a: Vec<f32>,
    pub v: Vec<f32>,
    pub a_stats: [f64; 3],
    pub v_stats: [f64; 3],
}

pub struct VersionInput {
    pub snapshot_revision: u64,
    pub alignment: u8,
    pub group: u8,
    pub channels: u8,
    pub level: u8,
    pub part: u32,
    pub parts: u32,
    pub offset: u32,
    pub total_count: u32,
    pub pair_range: Option<VersionRange>,
    pub whole_selection: Option<VersionRange>,
    pub source_total_frames: u64,
    pub source_rate_hz: u32,
    pub source_frames_per_bin: u32,
    pub pair_frames_per_tick: u32,
    pub centers: Vec<f64>,
    pub a_pass: Vec<u8>,
    pub series: Vec<VersionPairInput>,
    pub gain: f64,
    pub a_balance: [f64; 4],
    pub v_balance: [f64; 4],
    pub a_blauert: f64,
    pub v_blauert: f64,
}

#[derive(Clone, PartialEq, Eq)]
pub(super) struct VersionKey {
    alignment: u8,
    group: u8,
    channels: u8,
    level: u8,
    parts: u32,
    total_count: u32,
    pair_range: Option<VersionRange>,
    whole_selection: Option<VersionRange>,
    source_total_frames: u64,
    source_rate_hz: u32,
    source_frames_per_bin: u32,
    pair_frames_per_tick: u32,
    gain: u64,
}

impl VersionKey {
    pub(super) fn same_control(&self, other: &Self) -> bool {
        let companion = matches!((self.group, other.group), (2, 3) | (3, 2));
        self.alignment == other.alignment
            && (self.group == other.group || companion)
            && self.channels == other.channels
            && self.level == other.level
            && self.gain == other.gain
            && self.pair_range.map(|range| range.rate_hz)
                == other.pair_range.map(|range| range.rate_hz)
            && self.whole_selection == other.whole_selection
            && self.source_total_frames == other.source_total_frames
            && self.source_rate_hz == other.source_rate_hz
            && self.source_frames_per_bin == other.source_frames_per_bin
            && self.pair_frames_per_tick == other.pair_frames_per_tick
    }
}

#[derive(Serialize)]
struct Pair<T> {
    a: T,
    v: T,
}

#[derive(Serialize)]
struct Data {
    #[serde(skip_serializing_if = "Option::is_none")]
    source_rate_hz: Option<u32>,
    #[serde(skip_serializing_if = "Option::is_none")]
    source_total_frames: Option<u64>,
    #[serde(skip_serializing_if = "Option::is_none")]
    frames_per_bin: Option<u32>,
    #[serde(skip_serializing_if = "Option::is_none")]
    frames_per_tick: Option<u32>,
    #[serde(skip_serializing_if = "Option::is_none")]
    a_pass: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    tone: Option<Tone>,
    #[serde(skip_serializing_if = "Option::is_none")]
    v_gain_db: Option<f64>,
    values: BTreeMap<&'static str, Pair<String>>,
    #[serde(skip_serializing_if = "BTreeMap::is_empty")]
    ranges: BTreeMap<&'static str, Pair<Option<[f64; 3]>>>,
}

#[derive(Serialize)]
struct Tone {
    centers: String,
    balance_dbfs: Pair<[Option<f64>; 4]>,
    blauert_db: Pair<Option<f64>>,
}

#[derive(Serialize)]
struct Wire {
    version: u8,
    reference_revision: u64,
    snapshot_revision: u64,
    alignment: &'static str,
    group: &'static str,
    channels: u8,
    level: &'static str,
    pair_range: Option<VersionRange>,
    whole_selection: Option<VersionRange>,
    part: u32,
    parts: u32,
    offset: u32,
    total_count: u32,
    data: Option<Data>,
}

#[derive(Clone)]
pub struct ReferenceVersionPart {
    pub(super) reference_revision: u64,
    pub(super) snapshot_revision: u64,
    pub(super) index: u32,
    pub(super) count: u32,
    pub(super) key: VersionKey,
    pub(super) json: String,
}

type Metric = (&'static str, f32, f32);
type MetricGroup = (&'static str, u32, u32, &'static [Metric]);
const LW: Metric = ("lufs_s", -150.0, 60.0);
const CREST: Metric = ("crest", 0.0, 150.0);

fn group(code: u8) -> Option<MetricGroup> {
    let spec: MetricGroup = match code {
        0 => ("state", 0, 1, &[]),
        1 => ("tone", 64, 64, &[("median", -300.0, 120.0)]),
        2 => (
            "whole",
            2048,
            192,
            &[("peak", 0.0, 1.0e6), ("rms", 0.0, 1.0e6)],
        ),
        3 => ("whole_detail", 2048, 192, &[LW, CREST]),
        4 => (
            "dynamics",
            300,
            150,
            &[CREST, LW, ("attack_db", -150.0, 150.0), ("onset", 0.0, 1.0)],
        ),
        5 => (
            "stereo",
            300,
            150,
            &[("width_percent", 0.0, 150.0), ("correlation", -1.0, 1.0)],
        ),
        _ => return None,
    };
    Some(spec)
}

fn statistics(values: [f64; 3], lo: f32, hi: f32) -> Option<Option<[f64; 3]>> {
    if values.iter().all(|v| v.is_nan()) {
        return Some(None);
    }
    let [a, b, c] = values.map(|v| encode::scalar(v, f64::from(lo), f64::from(hi)).flatten());
    let range = [a?, b?, c?];
    (range[0] <= range[1] && range[1] <= range[2]).then_some(Some(range))
}

fn balance(values: [f64; 4]) -> Option<[Option<f64>; 4]> {
    let [a, b, c, d] = values.map(|v| encode::scalar(v, -300.0, 120.0));
    Some([a?, b?, c?, d?])
}

impl ReferenceVersionPart {
    pub fn new(reference_revision: u64, input: VersionInput) -> Option<Self> {
        if !(1..=MAX_REFERENCE_REVISION).contains(&reference_revision)
            || !(1..=MAX_REFERENCE_REVISION).contains(&input.snapshot_revision)
            || !(1..=2).contains(&input.channels)
            || input.pair_range.is_some_and(|r| !r.valid())
            || input.whole_selection.is_some_and(|r| !r.valid())
        {
            return None;
        }
        let alignment = match input.alignment {
            1 => "aligned",
            2 => "not_aligned",
            3 => "aligning",
            _ => return None,
        };
        let level = match input.level {
            0 => "unknown",
            1 => "matched",
            2 => "original",
            _ => return None,
        };
        let (group_name, limit, chunk, metrics) = group(input.group)?;
        let whole = matches!(input.group, 2 | 3);
        let ticks = matches!(input.group, 4 | 5);
        let tone = input.group == 1;
        let has_values = input.group != 0;
        let gain = encode::scalar(input.gain, -120.0, 120.0)?;
        if input.parts == 0
            || input.parts > 11
            || input.part >= input.parts
            || input.total_count > limit
            || input.series.len() != metrics.len()
            || input.parts != input.total_count.div_ceil(chunk).max(1)
            || input.offset != input.part.checked_mul(chunk)?
            || input.offset > input.total_count
            || (has_values
                && (input.alignment != 1 || input.total_count == 0 || input.pair_range.is_none()))
            || (!has_values
                && (input.alignment != 1
                    && (input.pair_range.is_some() || input.whole_selection.is_some())))
            || (tone && input.total_count != 64)
        {
            return None;
        }
        if whole {
            let rate = input.source_rate_hz;
            if !(8_000..=384_000).contains(&rate)
                || !(1..=MAX_REFERENCE_REVISION).contains(&input.source_total_frames)
                || input.source_frames_per_bin == 0
                || input.whole_selection.is_some_and(|r| {
                    r.rate_hz != rate || r.end_sample_exclusive as u64 > input.source_total_frames
                })
                || u64::from(input.total_count)
                    != input
                        .source_total_frames
                        .div_ceil(u64::from(input.source_frames_per_bin))
            {
                return None;
            }
        } else if input.source_rate_hz != 0
            || input.source_total_frames != 0
            || input.source_frames_per_bin != 0
            || input.whole_selection.is_some()
        {
            return None;
        }
        if ticks {
            let pair = input.pair_range?;
            if input.pair_frames_per_tick != pair.rate_hz / 10
                || (pair.end_sample_exclusive - pair.start_sample) as u64
                    != u64::from(input.total_count) * u64::from(input.pair_frames_per_tick)
            {
                return None;
            }
        } else if input.pair_frames_per_tick != 0 {
            return None;
        }
        let length = (input.total_count - input.offset).min(chunk) as usize;
        if input.group == 2 {
            if input.a_pass.len() != length || input.a_pass.iter().any(|&v| v > 2) {
                return None;
            }
        } else if !input.a_pass.is_empty() {
            return None;
        }
        let mut values = BTreeMap::new();
        let mut ranges = BTreeMap::new();
        for ((name, lo, hi), pair) in metrics.iter().copied().zip(&input.series) {
            if pair.a.len() != length
                || pair.v.len() != length
                || (input.group == 5
                    && input.channels == 1
                    && pair.a.iter().chain(&pair.v).any(|v| !v.is_nan()))
                || (input.group == 2
                    && input
                        .a_pass
                        .iter()
                        .zip(&pair.a)
                        .any(|(&pass, value)| pass == 0 && !value.is_nan()))
            {
                return None;
            }
            values.insert(
                name,
                Pair {
                    a: encode::values(&pair.a, lo, hi)?,
                    v: encode::values(&pair.v, lo, hi)?,
                },
            );
            let (a, v) = (
                statistics(pair.a_stats, lo, hi)?,
                statistics(pair.v_stats, lo, hi)?,
            );
            if (a.is_some() || v.is_some())
                && (input.part != 0 || (input.group == 5 && input.channels == 1))
            {
                return None;
            }
            if a.is_some() || v.is_some() {
                ranges.insert(name, Pair { a, v });
            }
        }
        let tone = if tone {
            if input.centers.len() != 64 {
                return None;
            }
            // The shared 64-point axis is fixed. A low-rate pair keeps the
            // axis but must mark unobservable bands missing on both sides.
            let nyquist = f64::from(input.pair_range?.rate_hz) * 0.5;
            let pair = input.series.first()?;
            if input
                .centers
                .iter()
                .zip(pair.a.iter().zip(&pair.v))
                .any(|(&hz, (a, v))| hz > nyquist && (!a.is_nan() || !v.is_nan()))
            {
                return None;
            }
            Some(Tone {
                centers: encode::centers(&input.centers)?,
                balance_dbfs: Pair {
                    a: balance(input.a_balance)?,
                    v: balance(input.v_balance)?,
                },
                blauert_db: Pair {
                    a: encode::scalar(input.a_blauert, -150.0, 150.0)?,
                    v: encode::scalar(input.v_blauert, -150.0, 150.0)?,
                },
            })
        } else {
            if !input.centers.is_empty()
                || input
                    .a_balance
                    .iter()
                    .chain(&input.v_balance)
                    .any(|v| !v.is_nan())
                || !input.a_blauert.is_nan()
                || !input.v_blauert.is_nan()
            {
                return None;
            }
            None
        };
        let data = has_values.then_some(Data {
            source_rate_hz: whole.then_some(input.source_rate_hz),
            source_total_frames: whole.then_some(input.source_total_frames),
            frames_per_bin: whole.then_some(input.source_frames_per_bin),
            frames_per_tick: ticks.then_some(input.pair_frames_per_tick),
            a_pass: (input.group == 2).then(|| encode::octets(&input.a_pass)),
            tone,
            v_gain_db: gain,
            values,
            ranges,
        });
        let wire = Wire {
            version: 1,
            reference_revision,
            snapshot_revision: input.snapshot_revision,
            alignment,
            group: group_name,
            channels: input.channels,
            level,
            pair_range: input.pair_range,
            whole_selection: input.whole_selection,
            part: input.part,
            parts: input.parts,
            offset: input.offset,
            total_count: input.total_count,
            data,
        };
        let json = serde_json::to_string(&wire).ok()?;
        if json.len() > MAX_PART_BYTES {
            return None;
        }
        Some(Self {
            reference_revision,
            snapshot_revision: input.snapshot_revision,
            index: input.part,
            count: input.parts,
            key: VersionKey {
                alignment: input.alignment,
                group: input.group,
                channels: input.channels,
                level: input.level,
                parts: input.parts,
                total_count: input.total_count,
                pair_range: input.pair_range,
                whole_selection: input.whole_selection,
                source_total_frames: input.source_total_frames,
                source_rate_hz: input.source_rate_hz,
                source_frames_per_bin: input.source_frames_per_bin,
                pair_frames_per_tick: input.pair_frames_per_tick,
                gain: gain.map_or(0x7ff8_0000_0000_0000, f64::to_bits),
            },
            json,
        })
    }
}
