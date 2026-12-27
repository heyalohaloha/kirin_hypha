//! Optional POST Watch facts: 2MIX LEVEL/SPACE/FREQ, or TRACK FREQ alone.
use super::{Facet, FacetBody, Frame, Measurement, ReferenceCompare, ReferenceLu, WatchView};
use crate::channel_layout::ChannelRole;
use crate::meter_session::{
    MeterSessionPublication, MeterSessionSnapshot, WatchMixRead, WatchObservation,
};
use crate::spectrum_runtime::{SpectrumRuntime, WatchSpectrumProof};
use crate::stereo_meter::{BalanceState, STEREO_FIELD_SIZE};
#[path = "mix_display_level.rs"]
mod level;
#[path = "mix_display_spectrum.rs"]
mod spectrum;
use serde::Serialize;
pub(super) use spectrum::Spectrum;
use std::cell::{Cell, RefCell};
use std::time::{Duration, Instant};

const PERIOD: Duration = Duration::from_millis(200);

#[derive(Default)]
pub(super) struct Cache {
    last_build: Option<Instant>,
    measurement: Option<Measurement>,
    revision: u64,
    cached: Option<Cached>,
    reference_lu: Option<ReferenceLu>,
    reference_compare: Option<ReferenceCompare>,
}

pub(super) struct Cached {
    encoded: RefCell<Option<(u64, String)>>,
    revision: u64,
    scope: (u64, u64),
    spectrum_proof: Option<WatchSpectrumProof>,
    sampled_at_ms: u64,
    measured_at: Instant,
    sample: Sample,
    /// Too many instances for everything: the table's loudness values only.
    level_only: Cell<bool>,
}

enum Projection<'a> {
    TwoMix(Option<&'a SpectrumRuntime>),
    Track(&'a SpectrumRuntime),
}

/// 2MIX always carries the running Spectrum; a TRACK row only while that page is shown.
pub(super) fn carries_spectrum(measurement: Option<Measurement>, view: Option<WatchView>) -> bool {
    match measurement {
        Some(Measurement::TwoMix) => true,
        Some(Measurement::Track) => view.is_some_and(WatchView::is_frequency_spectrum),
        None => false,
    }
}

impl Cache {
    pub(super) fn select_measurement(&mut self, measurement: Option<Measurement>) {
        if self.measurement != measurement {
            self.measurement = measurement;
            self.clear();
            // A confirmed measurement edge must not publish the other shape for one tick.
            // Within either shape the existing rate limit remains 5 Hz.
            self.last_build = None;
        }
    }

    pub(super) fn select_reference_lu(&mut self, value: Option<&ReferenceLu>) -> Option<()> {
        if self.reference_lu.as_ref() == value {
            return Some(());
        }
        let same_reference = self
            .reference_lu
            .as_ref()
            .zip(value)
            .is_some_and(|(old, next)| old.same_source(next));
        self.reference_lu = value.cloned();
        if !same_reference {
            // This setter is also called independently of the compare setter.
            // The next Watch build may occur between the two calls.
            self.reference_compare = None;
        }
        if let Some(cached) = self.cached.as_mut() {
            // Redact an old song/window/availability immediately, before the next 5 Hz build.
            if cached
                .sample
                .reference_lu
                .as_ref()
                .is_some_and(|old| value.is_none_or(|new| !old.same_source(new)))
            {
                self.revision = self.revision.checked_add(1)?;
                cached.revision = self.revision;
                cached.sample.reference_lu = None;
                cached.sample.reference_compare = None;
                cached.encoded.get_mut().take();
            }
        }
        Some(())
    }

    pub(super) fn select_reference_compare(
        &mut self,
        value: Option<&ReferenceCompare>,
    ) -> Option<()> {
        let value = value.filter(|v| {
            self.reference_lu
                .as_ref()
                .is_some_and(|lu| lu.revision() == v.reference_revision)
        });
        self.reference_compare = value.cloned();
        if let Some(cached) = self.cached.as_mut() {
            if cached.sample.reference_compare.as_ref().is_some_and(|old| {
                value.is_none_or(|new| !old.same_projection(new))
                    || cached
                        .sample
                        .reference_lu
                        .as_ref()
                        .is_none_or(|lu| lu.revision() != old.reference_revision)
            }) {
                self.revision = self.revision.checked_add(1)?;
                cached.revision = self.revision;
                cached.sample.reference_compare = None;
                cached.encoded.get_mut().take();
            }
        }
        Some(())
    }

    pub(super) fn clear(&mut self) {
        // A missing observation retires the old body, not the rate limit.
        self.cached = None;
    }

    fn retire_spectrum_if_needed(
        &mut self,
        runtime: Option<&SpectrumRuntime>,
        now: Instant,
    ) -> Option<()> {
        if let Some(cached) = self.cached.as_mut() {
            if cached.spectrum_proof.is_some_and(|proof| {
                !runtime
                    .and_then(|r| r.try_watch_spectrum(now, false))
                    .is_some_and(|(newest, input_end, _)| proof.may_retain(newest, now, input_end))
            }) {
                self.revision = self.revision.checked_add(1)?;
                cached.revision = self.revision;
                cached.spectrum_proof = None;
                cached.sample.spectrum = None;
                cached.encoded.get_mut().take();
            }
        }
        Some(())
    }

    #[cfg(test)]
    pub(super) fn read(
        &mut self,
        source: &MeterSessionPublication,
        observation: WatchObservation,
        sampled_at_ms: u64,
        now: Instant,
    ) -> Option<&Cached> {
        self.read_with_spectrum(source, observation, sampled_at_ms, now, None)
    }

    pub(super) fn read_with_spectrum(
        &mut self,
        source: &MeterSessionPublication,
        observation: WatchObservation,
        sampled_at_ms: u64,
        now: Instant,
        runtime: Option<&SpectrumRuntime>,
    ) -> Option<&Cached> {
        self.read_projected(
            source,
            observation,
            sampled_at_ms,
            now,
            Projection::TwoMix(runtime),
        )
    }

    pub(super) fn read_track_spectrum(
        &mut self,
        source: &MeterSessionPublication,
        observation: WatchObservation,
        sampled_at_ms: u64,
        now: Instant,
        runtime: &SpectrumRuntime,
    ) -> Option<&Cached> {
        self.read_projected(
            source,
            observation,
            sampled_at_ms,
            now,
            Projection::Track(runtime),
        )
    }

    fn read_projected(
        &mut self,
        source: &MeterSessionPublication,
        observation: WatchObservation,
        sampled_at_ms: u64,
        now: Instant,
        projection: Projection<'_>,
    ) -> Option<&Cached> {
        let (measurement, runtime) = match projection {
            Projection::TwoMix(runtime) => (Measurement::TwoMix, runtime),
            Projection::Track(runtime) => (Measurement::Track, Some(runtime)),
        };
        self.select_measurement(Some(measurement));
        let scope = (observation.generation, observation.measurement_epoch);
        if self.cached.as_ref().is_some_and(|old| old.scope != scope) {
            self.clear();
        }
        let due = self.last_build.is_none_or(|last| {
            now.checked_duration_since(last)
                .is_some_and(|age| age >= PERIOD)
        });
        let fresh = match source
            .watch_mix_snapshot(observation, due && measurement == Measurement::TwoMix)
        {
            WatchMixRead::Known(value) => value,
            WatchMixRead::Busy | WatchMixRead::Ahead => {
                if self.cached.as_ref().is_some_and(|old| {
                    now.saturating_duration_since(old.measured_at) > Duration::from_millis(1000)
                }) {
                    self.clear();
                }
                // Preserve the existing BLIND/FREQ retirement on this row.
                self.retire_spectrum_if_needed(runtime, now)?;
                return self.cached.as_ref();
            }
            WatchMixRead::Retired => {
                self.clear();
                return None;
            }
        };
        let spectrum_read = runtime.and_then(|runtime| runtime.try_watch_spectrum(now, due));
        if due {
            // Conversion and encoding are outside both publication locks. TRACK does not
            // copy a 2MIX meter snapshot or construct its LEVEL/SPACE sample.
            self.last_build = Some(now);
            let mut sample = match measurement {
                Measurement::TwoMix => Sample::from(fresh.as_ref()?),
                Measurement::Track => Sample::track(),
            };
            if measurement == Measurement::TwoMix {
                sample.reference_lu = self.reference_lu.clone();
                sample.reference_compare = self
                    .reference_compare
                    .as_ref()
                    .filter(|compare| {
                        sample
                            .reference_lu
                            .as_ref()
                            .is_some_and(|lu| lu.revision() == compare.reference_revision)
                    })
                    .cloned();
            }
            let spectrum_proof = spectrum_read.and_then(|(proof, _, frames)| {
                sample.spectrum = Spectrum::from_frames(&frames?);
                sample.spectrum.as_ref().map(|_| proof)
            });
            if let Some(last) = self.cached.as_mut().filter(|last| last.sample == sample) {
                last.spectrum_proof = spectrum_proof;
                last.measured_at = observation.measured_at;
                if last.sampled_at_ms != sampled_at_ms {
                    last.sampled_at_ms = sampled_at_ms;
                    last.encoded.get_mut().take();
                }
            } else {
                self.revision = self.revision.checked_add(1)?;
                self.cached = Some(Cached {
                    encoded: RefCell::new(None),
                    revision: self.revision,
                    scope,
                    spectrum_proof,
                    sampled_at_ms,
                    measured_at: observation.measured_at,
                    sample,
                    level_only: Cell::new(false),
                });
            }
        } else if let Some(cached) = self.cached.as_mut() {
            // Retirement is immediate, even between 5 Hz value rebuilds. Do not read or
            // synthesize new numbers; re-encode with null and the same admitted shape.
            if cached.spectrum_proof.is_some_and(|cached| {
                !spectrum_read
                    .is_some_and(|(newest, input_end, _)| cached.may_retain(newest, now, input_end))
            }) {
                self.revision = self.revision.checked_add(1)?;
                cached.revision = self.revision;
                cached.spectrum_proof = None;
                cached.sample.spectrum = None;
                cached.encoded.get_mut().take();
            }
        }
        self.cached.as_ref()
    }
}

#[derive(Serialize)]
struct Wire<'a> {
    version: u8,
    seq: u64,
    sampled_at_ms: u64,
    #[serde(flatten)]
    sample: &'a Sample,
}

impl Cached {
    pub(super) fn reference_revision(&self) -> Option<u64> {
        self.sample.reference_lu.as_ref().map(ReferenceLu::revision)
    }

    pub(super) fn render(&self, seq: u64) -> Option<String> {
        let mut encoded = self.encoded.borrow_mut();
        if self.level_only.get() {
            return self.render_level(seq);
        }
        if encoded.as_ref().is_none_or(|(old, _)| *old != seq) {
            let wire = Wire {
                version: 1,
                seq,
                sampled_at_ms: self.sampled_at_ms,
                sample: &self.sample,
            };
            *encoded = Some((seq, serde_json::to_string(&wire).ok()?));
        }
        encoded.as_ref().map(|(_, json)| json.clone())
    }
}

pub(super) fn facet<'a>(frame: &Frame<'a>) -> Option<Facet<'a>> {
    let cached = frame.mix_display?;
    // The narrow and the whole object are two states of the same revision.
    let state = (cached.revision, cached.level_only.get());
    Facet::new(state, FacetBody::MixDisplay(cached))
}

#[derive(PartialEq, Serialize)]
struct Sample {
    #[serde(skip_serializing_if = "Option::is_none")]
    level: Option<Level>,
    #[serde(skip_serializing_if = "Option::is_none")]
    space: Option<Space>,
    spectrum: Option<Spectrum>,
    #[serde(skip_serializing_if = "Option::is_none")]
    reference_lu: Option<ReferenceLu>,
    #[serde(skip_serializing_if = "Option::is_none")]
    reference_compare: Option<ReferenceCompare>,
}

impl Sample {
    fn track() -> Self {
        Self {
            level: None,
            space: None,
            spectrum: None,
            reference_lu: None,
            reference_compare: None,
        }
    }
}

#[derive(PartialEq, Serialize)]
struct Level {
    lufs_i: Option<f64>,
    lra: Option<f64>,
    max_true_peak: Option<f64>,
    max_lufs_m: Option<f64>,
    plr: Option<f64>,
    song_psr: Option<f64>,
    clip_events: Option<[u64; 2]>,
}

#[derive(PartialEq, Serialize)]
#[serde(rename_all = "snake_case")]
pub(super) enum Balance {
    Numeric,
    LeftOnly,
    RightOnly,
    Unavailable,
}

#[derive(PartialEq, Serialize)]
pub(super) struct Space {
    pub(super) correlation: Option<f64>,
    pub(super) balance_db: Option<f64>,
    pub(super) balance_state: Balance,
    pub(super) field_size: usize,
    pub(super) field_observations: u8,
    pub(super) field: Option<String>,
    pub(super) mono_sum_db: [Option<f64>; 32],
    pub(super) mono_sum_approximate_below_hz: Option<f64>,
}

fn rounded(value: Option<f64>, scale: f64) -> Option<f64> {
    let rounded = (value? * scale).round() / scale;
    rounded
        .is_finite()
        .then_some(if rounded == 0.0 { 0.0 } else { rounded })
}

impl From<&MeterSessionSnapshot> for Sample {
    fn from(snapshot: &MeterSessionSnapshot) -> Self {
        let stereo = &snapshot.stereo;
        let clip = |role| {
            snapshot
                .layout
                .index_of(role)
                .map_or(0, |i| stereo.clip_events[i])
        };
        let clip_events = (snapshot.layout.channel_count() != 1)
            .then(|| [clip(ChannelRole::Left), clip(ChannelRole::Right)]);
        let balance_db = rounded(stereo.balance_db, 100.0);
        let balance_state = match stereo.balance_state {
            BalanceState::Numeric if balance_db.is_some() => Balance::Numeric,
            BalanceState::LeftOnly => Balance::LeftOnly,
            BalanceState::RightOnly => Balance::RightOnly,
            _ => Balance::Unavailable,
        };
        let field_observations = stereo.field_observation_count.min(30);
        Self {
            level: Some(Level {
                lufs_i: rounded(snapshot.summary.lufs_i, 100.0),
                lra: rounded(
                    snapshot
                        .summary
                        .lra
                        .filter(|_| snapshot.active_seconds() >= 60.0),
                    10.0,
                ),
                max_true_peak: rounded(snapshot.summary.max_true_peak, 100.0),
                max_lufs_m: rounded(snapshot.max_lufs_m, 100.0),
                plr: rounded(snapshot.plr, 100.0),
                song_psr: rounded(snapshot.song_psr, 100.0),
                clip_events,
            }),
            space: Some(Space {
                correlation: rounded(stereo.correlation, 100.0),
                balance_db: (balance_state == Balance::Numeric)
                    .then_some(balance_db)
                    .flatten(),
                balance_state,
                field_size: STEREO_FIELD_SIZE,
                field_observations,
                field: (field_observations != 0).then(|| base64(&stereo.field_density)),
                mono_sum_db: stereo
                    .mono_sum_db
                    .map(|level| rounded(level.map(f64::from), 10.0)),
                mono_sum_approximate_below_hz: rounded(
                    Some(f64::from(stereo.mono_sum_approximate_below_hz)).filter(|hz| *hz > 0.0),
                    100.0,
                ),
            }),
            spectrum: None,
            reference_lu: None,
            reference_compare: None,
        }
    }
}

pub(super) fn base64(bytes: &[u8]) -> String {
    const KEYS: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut result = String::with_capacity(bytes.len().div_ceil(3) * 4);
    for chunk in bytes.chunks(3) {
        let a = chunk[0];
        let b = chunk.get(1).copied().unwrap_or(0);
        let c = chunk.get(2).copied().unwrap_or(0);
        result.push(KEYS[usize::from(a >> 2)] as char);
        result.push(KEYS[usize::from(((a & 3) << 4) | (b >> 4))] as char);
        result.push(if chunk.len() >= 2 {
            KEYS[usize::from(((b & 15) << 2) | (c >> 6))] as char
        } else {
            '='
        });
        result.push(if chunk.len() == 3 {
            KEYS[usize::from(c & 63)] as char
        } else {
            '='
        });
    }
    result
}

#[cfg(test)]
#[path = "mix_display_tests.rs"]
mod tests;
