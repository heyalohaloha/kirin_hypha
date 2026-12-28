//! U31 local, non-realtime measurement document. No audio, paths or sender.
use crate::measure_presentation::{
    ordinary_segments, visual_point, CurveCoverage, MeasureState, VisualPoint,
};
use serde::{Deserialize, Serialize};
use std::collections::HashSet;
use std::io::{self, Read, Write};

#[path = "measure_export_hardware.rs"]
mod hardware;
#[path = "measure_export_label.rs"]
mod label;
pub(crate) use label::share_visible_label;
#[path = "measure_export_modes.rs"]
mod modes;
pub use modes::{Basis, Source};
#[path = "measure_export_probe_plan.rs"]
mod probe_plan;

pub const SCHEMA_VERSION: u16 = 1;
// A bounded, reviewed local document. Do not accept a stream of unbounded
// audio or historical documents concatenated in place of a measurement.
pub const MAX_LOCAL_JSON_BYTES: usize = 16 * 1024 * 1024;

#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Wrapper {
    Au,
    Vst3,
    Aax,
}

#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum SignalKind {
    Sine,
    Steps,
    Sweep,
    Pink,
}

/// Independently recorded prefix, outside the analyzed signal body.
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct SyncPrefix {
    pub frames: u32,
    pub peak_dbfs: f64,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Plan {
    pub id: String,
    pub signal: Option<SignalKind>,
    pub seed: Option<u64>,
    pub levels_dbfs: Vec<f64>,
    pub frequencies_hz: Vec<f64>,
    /// Ordered sample count per level, for one stepped tone only.
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub step_frames: Vec<u32>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub sync_prefix: Option<SyncPrefix>,
    /// Frames in the analyzed body, excluding any synchronization prefix.
    pub duration_samples: u64,
    pub repeats: u8,
    pub delay_samples: Option<f64>,
    pub calibration_id: Option<String>,
}

impl Plan {
    /// Expected digital capture length, without guessing or including the
    /// prefix in the body. No capture or test-signal admission is implied.
    pub fn recorded_capture_frames(&self) -> Option<u64> {
        match self.sync_prefix {
            None => Some(self.duration_samples),
            Some(prefix)
                if self.signal.is_some()
                    && prefix.frames == crate::measure_probe_signal::SYNC_FRAMES
                    && (-120.0..=0.0).contains(&prefix.peak_dbfs) =>
            {
                self.duration_samples.checked_add(u64::from(prefix.frames))
            }
            Some(_) => None,
        }
    }

    fn valid_step_schedule(&self) -> bool {
        if self.signal != Some(SignalKind::Steps) {
            return self.step_frames.is_empty();
        }
        self.frequencies_hz.len() == 1
            && !self.step_frames.is_empty()
            && self.step_frames.len() == self.levels_dbfs.len()
            && self.step_frames.iter().all(|&length| length >= 2)
            && self
                .step_frames
                .iter()
                .try_fold(0_u64, |total, &length| total.checked_add(u64::from(length)))
                == Some(self.duration_samples)
    }

    /// Reconstitute the ordered per-level timing the U03 table consumes.
    /// Non-steps and incomplete historic plans never invent default lengths.
    pub fn recorded_steps(&self) -> Option<Vec<crate::measure_probe_signal::LevelStep>> {
        if self.signal != Some(SignalKind::Steps)
            || !self.valid_step_schedule()
            || !self.levels_dbfs.iter().all(|n| (-120.0..=0.0).contains(n))
        {
            return None;
        }
        Some(
            self.step_frames
                .iter()
                .zip(&self.levels_dbfs)
                .map(
                    |(&frames, &peak_dbfs)| crate::measure_probe_signal::LevelStep {
                        frames,
                        peak_dbfs,
                    },
                )
                .collect(),
        )
    }
}

/// Exact measured endpoints, not a reconstruction from a spread or center.
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
#[serde(tag = "kind", rename_all = "snake_case", deny_unknown_fields)]
pub enum PlotEvidence {
    Varying { min: f64, max: f64 },
    History { after_silence: f64, after_loud: f64 },
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct PlotPoint {
    pub frequency_hz: f64,
    pub value: Option<f64>,
    pub spread: Option<f64>,
    pub state: MeasureState,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub evidence: Option<PlotEvidence>,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Metric {
    pub id: String,
    pub unit: String,
    pub value: Option<f64>,
    pub basis: Basis,
    pub spread: Option<f64>,
    pub state: MeasureState,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub evidence: Option<PlotEvidence>,
    pub curve: Vec<PlotPoint>,
}

// Export-only naming for exact executable aliases in the existing OS reader
// allowlist. This is not DAW detection, supported-format admission or version
// certification. In particular an unknown host or Developer build is not
// recast as a supported product; full paths and fuzzy matches are not accepted.
pub(crate) fn os_daw_label(raw: &str) -> &str {
    [
        // Native macOS executable name; this is only the displayed origin.
        ("Live", "Ableton Live"),
        ("Ableton Live 12 Suite", "Ableton Live"),
        ("Ableton Live 12 Suite.exe", "Ableton Live"),
        ("BitwigPluginHost-ARM64-NEON", "Bitwig Studio"),
        ("BitwigAudioEngine-ARM64-NEON", "Bitwig Studio"),
        ("BitwigPluginHost-X64-SSE41", "Bitwig Studio"),
        ("BitwigPluginHost-X64-SSE41.exe", "Bitwig Studio"),
        ("BitwigAudioEngine-X64-AVX2", "Bitwig Studio"),
        ("BitwigAudioEngine-X64-AVX2.exe", "Bitwig Studio"),
        ("REAPER.exe", "REAPER"),
        ("reaper64.exe", "REAPER"),
        ("Studio One.exe", "Studio One"),
        ("Studio Pro.exe", "Studio Pro"),
        ("Sonar", "Cakewalk Sonar"),
        ("Sonar.exe", "Cakewalk Sonar"),
        ("Cakewalk Sonar.exe", "Cakewalk Sonar"),
        ("Cakewalk.exe", "Cakewalk"),
        ("ProTools", "Pro Tools"),
        ("ProTools.exe", "Pro Tools"),
        ("Pro Tools.exe", "Pro Tools"),
        // Known Cubase 16 executable basename from normal Windows host identity.
        ("Cubase16", "Cubase 16"),
        ("Cubase16.exe", "Cubase 16"),
    ]
    .iter()
    .find_map(|&(alias, label)| raw.eq_ignore_ascii_case(alias).then_some(label))
    .unwrap_or(raw)
}

fn write_os_daw_label<S: serde::Serializer>(raw: &str, serializer: S) -> Result<S::Ok, S::Error> {
    serializer.serialize_str(os_daw_label(raw))
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct MeasureDocument {
    pub schema_version: u16,
    pub hypha_version: String,
    pub os: String,
    pub wrapper: Wrapper,
    pub measured_at_unix_ms: u64,
    #[serde(serialize_with = "write_os_daw_label")]
    pub daw: String,
    pub sample_rate_hz: u32,
    pub buffer_frames: u32,
    pub project_hash: String,
    // Opaque identifiers from the existing pair locator, not numeric
    // addresses or truncated UUIDs.
    pub pre_instance_id: String,
    pub post_instance_id: String,
    pub pair_name: String,
    pub source: Source,
    pub condition_name: String,
    pub plan: Plan,
    pub results: Vec<Metric>,
    /// Reserved: no new judgment UI is needed for v1.
    pub judgment: Option<String>,
}

#[derive(Debug)]
pub enum ExportError {
    Invalid,
    TooLarge,
    Json(serde_json::Error),
    Io(io::Error),
}

fn finite(value: Option<f64>) -> bool {
    value.is_none_or(f64::is_finite)
}
fn spread(value: Option<f64>) -> bool {
    value.is_none_or(|n| n.is_finite() && n >= 0.0)
}
fn valid_value(state: MeasureState, value: Option<f64>) -> bool {
    use self::MeasureState::*;
    match state {
        Measured => value.is_some_and(f64::is_finite),
        LowCoherence | BelowFloor | OutOfRange | Uncalibrated | DelayUnstable | NotMeasured => {
            value.is_none()
        }
        // CHANGED is a previous-result annotation minted by comparison,
        // never the state of a newly captured result or persisted value.
        Changed => false,
        Varying | History => finite(value),
    }
}

fn valid_metric(metric: &Metric, sample_rate_hz: u32) -> bool {
    if !(8_000..=384_000).contains(&sample_rate_hz) {
        return false;
    }
    let nyquist_hz = f64::from(sample_rate_hz) / 2.0;
    let valid_basis = match metric.basis {
        Basis::Raw => true,
        Basis::Aligned { delay_samples } => delay_samples.is_finite(),
        Basis::Matched { gain_db } => gain_db.is_finite(),
    };
    !metric.id.is_empty()
        && valid_value(metric.state, metric.value)
        && valid_basis
        && spread(metric.spread)
        && crate::measure_presentation::repeats::valid_metric_spreads(metric, sample_rate_hz)
        && valid_evidence(metric.state, metric.value, metric.spread, metric.evidence)
        && metric
            .curve
            .iter()
            .all(|point| valid_plot_point(point, nyquist_hz))
        && metric
            .curve
            .windows(2)
            .all(|p| p[0].frequency_hz < p[1].frequency_hz)
}

fn valid_evidence(
    state: MeasureState,
    value: Option<f64>,
    spread: Option<f64>,
    evidence: Option<PlotEvidence>,
) -> bool {
    match (state, evidence) {
        (_, None) => true,
        (MeasureState::Varying, Some(PlotEvidence::Varying { min, max })) => {
            let width = max - min;
            min.is_finite()
                && max.is_finite()
                && min <= max
                && width.is_finite()
                && value.is_none_or(|number| (min..=max).contains(&number))
                && spread.is_none_or(|reported| {
                    let epsilon =
                        16.0 * f64::EPSILON * min.abs().max(max.abs()).max(width).max(1.0);
                    (reported - width).abs() <= epsilon
                })
        }
        (
            MeasureState::History,
            Some(PlotEvidence::History {
                after_silence,
                after_loud,
            }),
        ) => after_silence.is_finite() && after_loud.is_finite(),
        _ => false,
    }
}

fn valid_plot_point(point: &PlotPoint, nyquist_hz: f64) -> bool {
    point.frequency_hz.is_finite()
        && point.frequency_hz >= 0.0
        // Preserve the requested position, not a fabricated measured value.
        && (point.frequency_hz <= nyquist_hz || point.state == MeasureState::OutOfRange)
        && valid_value(point.state, point.value)
        && spread(point.spread)
        && valid_evidence(point.state, point.value, point.spread, point.evidence)
}

pub(crate) fn render_evidence(
    state: MeasureState,
    value: Option<f64>,
    evidence: Option<PlotEvidence>,
) -> VisualPoint {
    let (a, b) = match evidence {
        Some(PlotEvidence::Varying { min, max }) => (Some(min), Some(max)),
        Some(PlotEvidence::History {
            after_silence,
            after_loud,
        }) => (Some(after_silence), Some(after_loud)),
        None if state == MeasureState::Measured => (value, None),
        None => (None, None), // No inference from spread or nominal value.
    };
    visual_point(state, a, b)
}

/// A read-only, non-RT projection. It exposes the entire frequency grid to
/// state-aware consumers instead of pre-filtering rows and bridging gaps.
pub struct PreparedMetricCurve<'a> {
    pub id: &'a str,
    pub unit: &'a str,
    pub basis: Basis,
    summary: VisualPoint,
    points: Vec<(f64, VisualPoint)>,
}

impl PreparedMetricCurve<'_> {
    pub fn summary(&self) -> VisualPoint {
        self.summary
    }

    pub fn points(&self) -> &[(f64, VisualPoint)] {
        &self.points
    }

    pub fn coverage(&self) -> CurveCoverage {
        CurveCoverage::from_planned_grid(&self.points)
    }

    pub fn ordinary_segments(&self) -> impl Iterator<Item = [(f64, f64); 2]> + '_ {
        ordinary_segments(&self.points)
    }
}

impl Metric {
    pub fn prepare_curve(
        &self,
        sample_rate_hz: u32,
    ) -> Result<PreparedMetricCurve<'_>, ExportError> {
        if !valid_metric(self, sample_rate_hz) {
            return Err(ExportError::Invalid);
        }
        let points = self
            .curve
            .iter()
            .map(|point| {
                (
                    point.frequency_hz,
                    render_evidence(point.state, point.value, point.evidence),
                )
            })
            .collect();
        Ok(PreparedMetricCurve {
            id: &self.id,
            unit: &self.unit,
            basis: self.basis,
            summary: render_evidence(self.state, self.value, self.evidence),
            points,
        })
    }
}

pub(crate) fn valid_pair_identity(project_hash: &str, pre: &str, post: &str) -> bool {
    use crate::path_identity::is_path_safe_component;
    is_path_safe_component(project_hash)
        && is_path_safe_component(pre)
        && is_path_safe_component(post)
        && pre != post
}

/// Validate the exact capture contract before dispatch and on result readback.
/// The timeline is host-relative and signed; valid preroll is not discarded.
pub(crate) fn valid_capture_plan(
    source: Source,
    plan: &Plan,
    sample_rate_hz: u32,
    buffer_frames: u32,
) -> bool {
    let source_matches = match source {
        Source::Sound {
            start_sample,
            end_sample_exclusive,
        } => {
            start_sample < end_sample_exclusive
                && start_sample.abs_diff(end_sample_exclusive) == plan.duration_samples
                && plan.signal.is_none()
        }
        Source::Signal => match plan.signal {
            Some(SignalKind::Pink) => plan.seed.is_some(),
            Some(_) => true,
            None => false,
        },
    };
    source_matches
        && (8_000..=384_000).contains(&sample_rate_hz)
        && buffer_frames != 0
        && !plan.id.trim().is_empty()
        && plan.duration_samples != 0
        && plan.repeats != 0
        && plan.valid_step_schedule()
        && plan.recorded_capture_frames().is_some()
        && finite(plan.delay_samples)
        && plan.levels_dbfs.iter().all(|n| (-120.0..=0.0).contains(n))
        && plan
            .frequencies_hz
            .iter()
            .all(|n| n.is_finite() && *n > 0.0 && *n <= f64::from(sample_rate_hz) / 2.0)
}

pub(crate) fn validate(doc: &MeasureDocument) -> Result<(), ExportError> {
    // Identical exact-integer boundary for old local documents and newly written v1.
    if doc
        .plan
        .recorded_capture_frames()
        .is_some_and(|n| n > OS_JSON_EXACT_INTEGER)
        || matches!(doc.source, Source::Sound { start_sample, end_sample_exclusive }
            if start_sample.unsigned_abs() > OS_JSON_EXACT_INTEGER
                || end_sample_exclusive.unsigned_abs() > OS_JSON_EXACT_INTEGER)
    {
        return Err(ExportError::Invalid);
    }
    let mut ids = HashSet::new();
    let valid_metrics = doc.results.iter().all(|metric| {
        ids.insert(metric.id.as_str())
            && valid_metric(metric, doc.sample_rate_hz)
            && hardware::valid_hardware_units(metric, &doc.plan)
    });
    // Both standalone JSON and the owning adapter require an identifiable
    // result row. An explicit missing observation is valid; no rows is not.
    if doc.schema_version != SCHEMA_VERSION
        || !valid_capture_plan(doc.source, &doc.plan, doc.sample_rate_hz, doc.buffer_frames)
        || doc.results.is_empty()
        || !valid_metrics
        || doc.measured_at_unix_ms == 0
        || doc.hypha_version.is_empty()
        || doc.os.is_empty()
        || doc.daw.is_empty()
        || !valid_pair_identity(
            &doc.project_hash,
            &doc.pre_instance_id,
            &doc.post_instance_id,
        )
    {
        return Err(ExportError::Invalid);
    }
    Ok(())
}

include!("measure_export_local_io.rs");

#[cfg(test)]
#[path = "measure_export_tests.rs"]
mod tests;
#[cfg(test)]
#[path = "measure_export_varying_tests.rs"]
mod varying_tests;

#[cfg(test)]
#[path = "measure_export_alias_tests.rs"]
mod alias_tests;
#[cfg(test)]
#[path = "measure_export_privacy_tests.rs"]
mod privacy_tests;
