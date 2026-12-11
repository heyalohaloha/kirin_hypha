use serde::Serialize;

use super::{Cause, Facet, FacetBody, Frame};

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize)]
pub struct WatchView {
    domain: &'static str,
    page: &'static str,
    target: &'static str,
    time_range: Option<&'static str>,
}

impl WatchView {
    /// Editor wire coordinates, not serialized enum ordinals. Unknown or impossible tuple is absent.
    pub fn from_codes(domain: u8, page: u8, target: u8, range: u8) -> Option<Self> {
        let (domain, page) = match (domain, page) {
            (1, 1) => ("level", "summary"),
            (1, 2) => ("level", "vu"),
            (2, 3) => ("time", "history"),
            (2, 4) => ("time", "run"),
            (2, 5) => ("time", "drum"),
            (2, 6) => ("time", "sharp"),
            (2, 7) => ("time", "live"),
            (3, 8) => ("frequency", "spectrum"),
            (4, 9) => ("space", "space"),
            (5, 10) => ("reference", "reference"),
            _ => return None,
        };
        let target = match target {
            1 => "absolute",
            2 => "delta",
            _ => return None,
        };
        let time_range = match (domain, range) {
            ("time", 1) => Some("30s"),
            ("time", 2) => Some("2m"),
            ("time", 3) => Some("10m"),
            ("time", 4) => Some("2h"),
            ("time", 5) => Some("24h"),
            ("time", _) => return None,
            (_, 0) => None,
            _ => return None,
        };
        Some(Self {
            domain,
            page,
            target,
            time_range,
        })
    }
}

#[derive(Serialize)]
pub(super) struct Wire {
    #[serde(flatten)]
    view: WatchView,
    version: u8,
    pub(super) seq: u64,
    cause: Cause,
}

pub(super) fn facet<'a>(frame: &Frame<'a>) -> Option<Facet<'a>> {
    let (view, cause) = frame.view?;
    Facet::new(
        (view, cause),
        FacetBody::View(Wire {
            view,
            version: 1,
            seq: 0,
            cause,
        }),
    )
}

impl WatchView {
    pub(super) fn is_reference(self) -> bool {
        self.domain == "reference" && self.page == "reference"
    }

    pub(super) fn has_meter_detail(self) -> bool {
        (self.domain == "level" && matches!(self.page, "summary" | "vu"))
            || (self.domain == "time" && self.page != "sharp")
    }

    pub(super) fn is_sharp_time(self) -> bool {
        self.domain == "time" && self.page == "sharp"
    }
    pub(super) fn is_sharp_needle(self) -> bool {
        self.domain == "level" && self.page == "vu"
    }

    pub(super) fn is_run_summary(self) -> bool {
        self.domain == "time" && self.page == "run" && self.target == "absolute"
    }

    pub(super) fn is_time_or_level_pair(self) -> bool {
        self.target == "delta"
            && ((self.domain == "time" && matches!(self.page, "history" | "live"))
                || (self.domain == "level" && self.page == "summary"))
    }

    pub(super) fn is_frequency_delta(self) -> bool {
        self.is_frequency_spectrum() && self.target == "delta"
    }

    pub(super) fn is_frequency_spectrum(self) -> bool {
        self.domain == "frequency" && self.page == "spectrum"
    }

    pub(super) fn request_page(self) -> super::request::Page {
        super::request::Page {
            domain: self.domain.into(),
            page: self.page.into(),
            target: self.target.into(),
            time_range: self.time_range.map(str::to_owned),
        }
    }
}
