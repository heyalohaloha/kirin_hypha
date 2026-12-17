//! Local preference only: no inferred context, analysis data, or source identity.
use serde::Serialize;

use super::{Facet, FacetBody, Frame};

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize)]
pub enum Measurement {
    #[serde(rename = "track")]
    Track,
    #[serde(rename = "2mix")]
    TwoMix,
}

impl Measurement {
    pub fn from_code(code: u8) -> Option<Self> {
        match code {
            1 => Some(Self::Track),
            2 => Some(Self::TwoMix),
            _ => None,
        }
    }
}

#[derive(Serialize)]
pub(super) struct Wire {
    version: u8,
    pub(super) seq: u64,
    measurement: Measurement,
}

pub(super) fn facet<'a>(frame: &Frame<'a>) -> Option<Facet<'a>> {
    let measurement = frame.measurement?;
    Facet::new(
        measurement,
        FacetBody::Context(Wire {
            version: 1,
            seq: 0,
            measurement,
        }),
    )
}

#[cfg(test)]
#[path = "context_tests.rs"]
mod tests;
