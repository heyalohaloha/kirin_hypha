//! Closed wire representation for tagged measurement modes.
use serde::{Deserialize, Serialize};

#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
#[serde(tag = "mode", rename_all = "snake_case", from = "SourceWire")]
pub enum Source {
    Sound {
        start_sample: i64,
        end_sample_exclusive: i64,
    },
    Signal,
}

#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
#[serde(tag = "kind", rename_all = "snake_case", from = "BasisWire")]
pub enum Basis {
    Raw,
    Aligned { delay_samples: f64 },
    Matched { gain_db: f64 },
}

// In Serde, an internally tagged *unit* variant consumes and ignores
// its remaining fields. Empty struct variants enforce a closed map while
// retaining the same JSON tags and the public unit-variant API.
#[derive(Deserialize)]
#[serde(tag = "mode", rename_all = "snake_case", deny_unknown_fields)]
enum SourceWire {
    Sound {
        start_sample: i64,
        end_sample_exclusive: i64,
    },
    Signal {},
}

impl From<SourceWire> for Source {
    fn from(wire: SourceWire) -> Self {
        match wire {
            SourceWire::Sound {
                start_sample,
                end_sample_exclusive,
            } => Self::Sound {
                start_sample,
                end_sample_exclusive,
            },
            SourceWire::Signal {} => Self::Signal,
        }
    }
}

#[derive(Deserialize)]
#[serde(tag = "kind", rename_all = "snake_case", deny_unknown_fields)]
enum BasisWire {
    Raw {},
    Aligned { delay_samples: f64 },
    Matched { gain_db: f64 },
}

impl From<BasisWire> for Basis {
    fn from(wire: BasisWire) -> Self {
        match wire {
            BasisWire::Raw {} => Self::Raw,
            BasisWire::Aligned { delay_samples } => Self::Aligned { delay_samples },
            BasisWire::Matched { gain_db } => Self::Matched { gain_db },
        }
    }
}
