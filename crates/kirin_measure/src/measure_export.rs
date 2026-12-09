//! U31 local, non-realtime measurement document. No audio, paths or sender.
use crate::measure_presentation::MeasureState;
use serde::{Deserialize, Serialize};
use std::io::{self, Read, Write};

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

#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
#[serde(tag = "mode", rename_all = "snake_case", deny_unknown_fields)]
pub enum Source {
    Sound {
        start_sample: i64,
        end_sample_exclusive: i64,
    },
    Signal,
}

#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
#[serde(tag = "kind", rename_all = "snake_case", deny_unknown_fields)]
pub enum Basis {
    Raw,
    Aligned { delay_samples: f64 },
    Matched { gain_db: f64 },
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Plan {
    pub id: String,
    pub signal: Option<SignalKind>,
    pub seed: Option<u64>,
    pub levels_dbfs: Vec<f64>,
    pub frequencies_hz: Vec<f64>,
    pub duration_samples: u64,
    pub repeats: u8,
    pub delay_samples: Option<f64>,
    pub calibration_id: Option<String>,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct PlotPoint {
    pub frequency_hz: f64,
    pub value: Option<f64>,
    pub spread: Option<f64>,
    pub state: MeasureState,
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
    pub curve: Vec<PlotPoint>,
}

#[derive(Clone, Debug, PartialEq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct MeasureDocument {
    pub schema_version: u16,
    pub hypha_version: String,
    pub os: String,
    pub wrapper: Wrapper,
    pub measured_at_unix_ms: u64,
    pub daw: String,
    pub sample_rate_hz: u32,
    pub buffer_frames: u32,
    pub project_hash: String,
    pub pre_instance_id: u64,
    pub post_instance_id: u64,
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
    use MeasureState::*;
    match state {
        Measured => value.is_some_and(f64::is_finite),
        LowCoherence | BelowFloor | OutOfRange | Uncalibrated | DelayUnstable | NotMeasured => {
            value.is_none()
        }
        _ => finite(value),
    }
}

fn validate(doc: &MeasureDocument) -> Result<(), ExportError> {
    let valid_source = match doc.source {
        Source::Sound {
            start_sample,
            end_sample_exclusive,
        } => start_sample < end_sample_exclusive && doc.plan.signal.is_none(),
        Source::Signal => doc.plan.signal.is_some(),
    };
    let valid_metrics = doc.results.iter().all(|metric| {
        let valid_basis = match metric.basis {
            Basis::Raw => true,
            Basis::Aligned { delay_samples } => delay_samples.is_finite(),
            Basis::Matched { gain_db } => gain_db.is_finite(),
        };
        !metric.id.is_empty()
            && valid_value(metric.state, metric.value)
            && valid_basis
            && spread(metric.spread)
            && metric.curve.iter().all(|p| {
                p.frequency_hz.is_finite()
                    && p.frequency_hz >= 0.0
                    && valid_value(p.state, p.value)
                    && spread(p.spread)
            })
            && metric
                .curve
                .windows(2)
                .all(|p| p[0].frequency_hz < p[1].frequency_hz)
    });
    if doc.schema_version != SCHEMA_VERSION
        || !valid_source
        || !valid_metrics
        || !(8_000..=384_000).contains(&doc.sample_rate_hz)
        || doc.buffer_frames == 0
        || doc.measured_at_unix_ms == 0
        || doc.hypha_version.is_empty()
        || doc.os.is_empty()
        || doc.daw.is_empty()
        || doc.project_hash.is_empty()
        || doc.plan.id.is_empty()
        || doc.pre_instance_id == 0
        || doc.post_instance_id == 0
        || doc.pre_instance_id == doc.post_instance_id
        || doc.plan.duration_samples == 0
        || doc.plan.repeats == 0
        || !finite(doc.plan.delay_samples)
        || !doc
            .plan
            .levels_dbfs
            .iter()
            .all(|n| (-120.0..=0.0).contains(n))
        || !doc
            .plan
            .frequencies_hz
            .iter()
            .all(|n| n.is_finite() && *n > 0.0 && *n <= f64::from(doc.sample_rate_hz) / 2.0)
    {
        return Err(ExportError::Invalid);
    }
    Ok(())
}

/// The caller provides its already-chosen local file sink. No filesystem or
/// network address is accepted here, and the schema cannot carry audio data.
pub fn write_local_json(mut sink: impl Write, doc: &MeasureDocument) -> Result<(), ExportError> {
    validate(doc)?;
    let mut bounded = BoundedDocument::default();
    if let Err(error) = serde_json::to_writer_pretty(&mut bounded, doc) {
        return Err(if bounded.exceeded {
            ExportError::TooLarge
        } else {
            ExportError::Json(error)
        });
    }
    // Complete validation and bounded serialization before touching the sink.
    // The application still owns the user's file selection and atomic arrival.
    sink.write_all(&bounded.bytes).map_err(ExportError::Io)
}

#[derive(Default)]
struct BoundedDocument {
    bytes: Vec<u8>,
    exceeded: bool,
}

impl Write for BoundedDocument {
    fn write(&mut self, bytes: &[u8]) -> io::Result<usize> {
        if bytes.len() > MAX_LOCAL_JSON_BYTES - self.bytes.len() {
            self.exceeded = true;
            return Err(io::Error::new(
                io::ErrorKind::InvalidData,
                "measurement JSON size limit",
            ));
        }
        self.bytes.write(bytes)
    }

    fn flush(&mut self) -> io::Result<()> {
        Ok(())
    }
}

/// Read a single local document through the same version, mode, numerical
/// and per-point state checks as the writer. No file discovery or network.
pub fn read_local_json(source: impl Read) -> Result<MeasureDocument, ExportError> {
    let mut bytes = Vec::new();
    source
        .take(MAX_LOCAL_JSON_BYTES as u64 + 1)
        .read_to_end(&mut bytes)
        .map_err(ExportError::Io)?;
    if bytes.len() > MAX_LOCAL_JSON_BYTES {
        return Err(ExportError::TooLarge);
    }
    let doc = serde_json::from_slice(&bytes).map_err(ExportError::Json)?;
    validate(&doc)?;
    Ok(doc)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn versioned_json_roundtrip_contains_only_measurement_columns_and_sample_bounds() {
        let mut doc = MeasureDocument {
            schema_version: SCHEMA_VERSION,
            hypha_version: "1.1.60".into(),
            os: "macOS".into(),
            wrapper: Wrapper::Au,
            measured_at_unix_ms: 1,
            daw: "Logic".into(),
            sample_rate_hz: 48_000,
            buffer_frames: 128,
            project_hash: "fixture-hash".into(),
            pre_instance_id: 1,
            post_instance_id: 2,
            pair_name: String::new(),
            source: Source::Sound {
                start_sample: 16,
                end_sample_exclusive: 256,
            },
            condition_name: String::new(),
            plan: Plan {
                id: "plan".into(),
                signal: None,
                seed: None,
                levels_dbfs: vec![],
                frequencies_hz: vec![],
                duration_samples: 240,
                repeats: 3,
                delay_samples: None,
                calibration_id: None,
            },
            results: vec![Metric {
                id: "gain".into(),
                unit: "dB".into(),
                value: None,
                basis: Basis::Raw,
                spread: None,
                state: MeasureState::BelowFloor,
                curve: vec![],
            }],
            judgment: None,
        };
        let mut buffer = Vec::new();
        write_local_json(&mut buffer, &doc).unwrap();
        assert_eq!(read_local_json(buffer.as_slice()).unwrap(), doc);
        let mut json: serde_json::Value = serde_json::from_slice(&buffer).unwrap();
        assert_eq!(json["results"][0]["state"], "below_floor");
        assert_eq!(json["source"]["start_sample"], 16);
        assert_eq!(json["source"].as_object().unwrap().len(), 3);
        json["source"]["audio_samples"] = serde_json::json!([0.5, 0.2]);
        assert!(serde_json::from_value::<MeasureDocument>(json).is_err());

        doc.source = Source::Signal;
        doc.plan.signal = Some(SignalKind::Sweep);
        buffer.clear();
        write_local_json(&mut buffer, &doc).unwrap();
        let json: serde_json::Value = serde_json::from_slice(&buffer).unwrap();
        assert_eq!(json["source"], serde_json::json!({"mode":"signal"}));
        doc.results[0].value = Some(0.0);
        assert!(matches!(
            write_local_json(Vec::new(), &doc),
            Err(ExportError::Invalid)
        ));
    }

    #[test]
    fn local_read_limits_input_before_parsing_and_rejects_multiple_documents() {
        let input = io::repeat(b' ').take(MAX_LOCAL_JSON_BYTES as u64 + 1);
        assert!(matches!(read_local_json(input), Err(ExportError::TooLarge)));
        assert!(matches!(
            read_local_json(&b"{}{}"[..]),
            Err(ExportError::Json(_))
        ));
    }
}
