//! Separate prospective saved-result schema for an observed stopped LEVEL session.
//! Never extend or reinterpret strict SOUND/SIGNAL v1 or AUTO v2.
use serde::{Deserialize, Serialize};

use crate::measure_export::Wrapper;

pub const SCHEMA_VERSION: u8 = 3;
const MAX_SAFE_FRAMES: u64 = (1u64 << 53) - 1;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum Kind {
    StoppedLevel,
}

#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
#[serde(tag = "state", rename_all = "snake_case", deny_unknown_fields)]
pub enum Value {
    Exact { value: f64 },
    ProcessedPrefix { value: f64 },
    LowerBound { value: f64 },
    Unavailable,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum PeakCoverage {
    CompleteAnalysis,
    VerifiedNativeStopTail,
    ProcessedPrefixOnly,
    NoValue,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum LoudnessCoverage {
    CompleteAnalysis,
    VerifiedNoAdditionalGate,
    ProcessedPrefixOnly,
}

#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub struct Document {
    pub schema_version: u8,
    pub kind: Kind,
    pub wrapper: Wrapper,
    pub sample_rate_hz: u32,
    pub session_input_frames: u64,
    pub analyzed_frames: u64,
    pub loudness_coverage: LoudnessCoverage,
    pub integrated_lufs: Value,
    pub lra_lu: Value,
    pub max_tp_dbtp: Value,
    pub peak_coverage: PeakCoverage,
}

fn finite_in(value: f64, min: f64, max: f64) -> bool {
    value.is_finite() && (min..=max).contains(&value)
}

fn valid_loudness(value: Value, analyzed: u64, complete: bool, min: f64, max: f64) -> bool {
    match value {
        Value::Exact { value } => complete && finite_in(value, min, max),
        Value::ProcessedPrefix { value } => analyzed > 0 && !complete && finite_in(value, min, max),
        Value::Unavailable => true,
        Value::LowerBound { .. } => false, // A loudness prefix is not a lower bound.
    }
}

impl Document {
    /// Shape/coverage only. The future caller must obtain authenticated same-run
    /// coverage from the product; neither this type nor this validator proves it.
    pub fn validate(&self) -> bool {
        if self.schema_version != SCHEMA_VERSION
            || self.kind != Kind::StoppedLevel
            || !(8_000..=384_000).contains(&self.sample_rate_hz)
            || !(1..=MAX_SAFE_FRAMES).contains(&self.session_input_frames)
            || self.analyzed_frames > self.session_input_frames
        {
            return false;
        }
        let complete = self.analyzed_frames == self.session_input_frames;
        let exact_loudness = match self.loudness_coverage {
            LoudnessCoverage::CompleteAnalysis if complete => true,
            LoudnessCoverage::VerifiedNoAdditionalGate if self.analyzed_frames > 0 && !complete => {
                true
            }
            LoudnessCoverage::ProcessedPrefixOnly if !complete => false,
            _ => return false,
        };
        valid_loudness(
            self.integrated_lufs,
            self.analyzed_frames,
            exact_loudness,
            -400.0,
            400.0,
        ) && valid_loudness(
            self.lra_lu,
            self.analyzed_frames,
            exact_loudness,
            0.0,
            400.0,
        ) && match (self.peak_coverage, self.max_tp_dbtp) {
            (PeakCoverage::CompleteAnalysis, Value::Exact { value }) => {
                complete && finite_in(value, -400.0, 400.0)
            }
            (PeakCoverage::VerifiedNativeStopTail, Value::Exact { value }) => {
                self.analyzed_frames > 0 && !complete && finite_in(value, -400.0, 400.0)
            }
            (PeakCoverage::ProcessedPrefixOnly, Value::LowerBound { value }) => {
                self.analyzed_frames > 0 && !complete && finite_in(value, -400.0, 400.0)
            }
            (PeakCoverage::NoValue, Value::Unavailable) => true,
            _ => false,
        }
    }

    /// Encoding only; no new path, file destination or automatic caller.
    pub fn encode(&self) -> Option<Vec<u8>> {
        if !self.validate() {
            return None;
        }
        serde_json::to_vec(self).ok()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn control() -> Document {
        Document {
            schema_version: SCHEMA_VERSION,
            kind: Kind::StoppedLevel,
            wrapper: Wrapper::Vst3,
            sample_rate_hz: 48_000,
            session_input_frames: 48_000,
            analyzed_frames: 47_520,
            loudness_coverage: LoudnessCoverage::ProcessedPrefixOnly,
            integrated_lufs: Value::ProcessedPrefix { value: -23.0 },
            lra_lu: Value::Unavailable,
            max_tp_dbtp: Value::Exact { value: -0.2 },
            peak_coverage: PeakCoverage::VerifiedNativeStopTail,
        }
    }

    #[test]
    fn stopped_level_file_keeps_metric_statuses_independent() {
        let d = control();
        let actual: Document = serde_json::from_slice(&d.encode().unwrap()).unwrap();
        assert_eq!(actual, d);
        assert!(!Document {
            integrated_lufs: Value::Exact { value: -23.0 },
            ..d
        }
        .validate());
        assert!(!Document {
            peak_coverage: PeakCoverage::ProcessedPrefixOnly,
            ..d
        }
        .validate());
        assert!(Document {
            max_tp_dbtp: Value::LowerBound { value: -0.3 },
            peak_coverage: PeakCoverage::ProcessedPrefixOnly,
            ..d
        }
        .validate());
    }

    #[test]
    fn retained_tail_without_new_gate_can_finalize_loudness_independently() {
        let d = Document {
            loudness_coverage: LoudnessCoverage::VerifiedNoAdditionalGate,
            integrated_lufs: Value::Exact { value: -23.0 },
            lra_lu: Value::Exact { value: 5.0 },
            peak_coverage: PeakCoverage::ProcessedPrefixOnly,
            max_tp_dbtp: Value::LowerBound { value: -0.3 },
            ..control()
        };
        assert!(d.validate());
        let serialized: Document = serde_json::from_slice(&d.encode().unwrap()).unwrap();
        assert_eq!(d, serialized);
        assert!(!Document {
            analyzed_frames: 0,
            ..d
        }
        .validate());
    }

    #[test]
    fn stopped_level_file_exact_requires_complete_capture_or_separate_peak_witness() {
        let d = control();
        assert!(Document {
            analyzed_frames: d.session_input_frames,
            loudness_coverage: LoudnessCoverage::CompleteAnalysis,
            integrated_lufs: Value::Exact { value: -23.0 },
            lra_lu: Value::Exact { value: 5.0 },
            peak_coverage: PeakCoverage::CompleteAnalysis,
            ..d
        }
        .validate());
        assert!(!Document {
            max_tp_dbtp: Value::Exact { value: f64::NAN },
            ..d
        }
        .validate());
        assert!(!Document {
            analyzed_frames: d.session_input_frames + 1,
            ..d
        }
        .validate());
        assert!(!Document {
            schema_version: 1,
            ..d
        }
        .validate());
    }
}
