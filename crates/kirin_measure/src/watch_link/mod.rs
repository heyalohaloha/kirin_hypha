//! Additive local Watch projection; only the existing non-audio lease owner calls the writer.

mod chain_ab;
mod context;
pub use chain_ab::ChainAbInput;
mod desk;
mod display;
mod fast_vu;
mod watch_pulse;
pub(crate) use watch_pulse::WatchPulse;
mod fast_vu_v2_contract;
pub use display::LocalWatchDisplay;
pub use fast_vu_v2_contract::LiveVuCheckpoints;
mod focus;
mod format_scope;
mod meter_detail;
mod meter_display;
pub use meter_detail::MeterDetailPrefs;
mod meter_pre_needle;
mod meter_pre_space;
pub use meter_pre_needle::PreNeedleInput;
mod meter_run_summary;
pub use meter_run_summary::RunSummaryInput;
mod mix_display;
mod optional_view_facts;
mod owned_file;
mod permission;
mod playback_passes;
pub use playback_passes::{
    PlaybackPassEdge, PlaybackPassEnd, PlaybackPassEvent, PlaybackPassMetrics, PlaybackPasses,
};
mod reference_balance;
pub use reference_balance::{
    BalanceCurveInput, BalanceInput, BalanceLineInput, BalanceRowInput, BalanceShapeInput,
    ReferenceBalance,
};
mod reference_balance_encoding;
#[cfg(test)]
mod reference_balance_tests;
mod reference_series;
mod reference_series_wire;
mod reference_version;
#[cfg(test)]
mod reference_version_tests;
pub use reference_version::{ReferenceVersionPart, VersionInput, VersionPairInput, VersionRange};
mod reference_compare;
pub use reference_compare::ReferenceCompare;
mod reference_lu;
mod reference_match;
mod reference_opaque;
pub use reference_match::ReferenceMatchInput;
mod reference_state;
mod reference_version_state;
pub use reference_state::ReferenceStateInput;
pub use reference_version_state::ReferenceVersionStateInput;
mod reference_lu_detail;
pub use reference_lu::{ReferenceLu, ReferenceLuWindow, ReferenceLuZero};
pub use reference_lu_detail::ReferenceLuDetailInput;
mod reference_meters;
pub use reference_meters::{ReferenceMeterInput, ReferenceMeters};
#[cfg(test)]
mod reference_meters_tests;
mod reference_wire_parts;
mod request;
#[cfg(all(test, target_os = "macos"))]
mod request_contention_tests;
#[cfg(all(test, target_os = "macos"))]
mod request_session_tests;
mod request_view;
mod reverse;
mod reverse_publication;
pub use reverse::{CurrentAck, WatchRequest};
mod spectrum_compare;
mod time_pair_proof;
mod time_sharp;
pub use time_pair_proof::{TimePairInput, TimeW5Input};
pub use time_sharp::{SharpInput, SharpNeedle};
mod spectrum_low_peaks;
mod spectrum_marks;
mod spectrum_psb;
pub use spectrum_low_peaks::LowPeaksInput;
pub use spectrum_marks::SpectrumMarksInput;
pub use spectrum_psb::PsbInput;
mod view;
mod writer;

use serde::Serialize;
#[cfg(test)]
use std::path::Path;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::Instant;
#[cfg(all(test, target_os = "macos"))]
use std::time::SystemTime;

use crate::channel_layout::MAX_ABI_CHANNELS;
use crate::SignalState;
pub use context::Measurement;
use meter_display::WatchMeterClock;
pub(crate) use meter_display::{sanitize_track_name, unix_ms};
pub use view::WatchView;
#[cfg(test)]
use writer::Link;
use writer::Writer;

const MAX_WATCH_BYTES: usize = 16 * 1024;
const MIX_DISPLAY_MAX_BYTES: usize = 3_072;
pub(crate) type WatchLevels = [Option<f64>; MAX_ABI_CHANNELS];

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Cause {
    User,
    #[default]
    Host,
    Restore,
    Request([u8; 36]),
}
impl Serialize for Cause {
    fn serialize<S: serde::Serializer>(&self, serializer: S) -> Result<S::Ok, S::Error> {
        match self {
            Self::User => serializer.serialize_str("user"),
            Self::Host => serializer.serialize_str("host"),
            Self::Restore => serializer.serialize_str("restore"),
            Self::Request(id) => {
                let id = std::str::from_utf8(id).map_err(serde::ser::Error::custom)?;
                serializer.collect_str(&format_args!("request:{id}"))
            }
        }
    }
}

#[derive(Clone, Default)]
struct Metadata {
    name: Option<String>,
    measurement: Option<Measurement>,
    reference_lu: Option<ReferenceLu>,
    reference_version_state: Option<Arc<reference_version_state::Stamp>>,
    chain_ab: Option<Arc<chain_ab::Stamp>>,
    reference_match: Option<Arc<reference_match::Stamp>>,
    last_expired_reference_handoff: Option<(u64, Instant)>,
    reference_state: Option<Arc<reference_state::Stamp>>,
    reference_lu_detail: Option<Arc<reference_lu_detail::Stamp>>,
    reference_compare: Option<ReferenceCompare>,
    reference_meters: Option<Arc<reference_wire_parts::StampedMeters>>,
    reference_series: reference_series::SeriesState,
    playback_passes: Option<Arc<PlaybackPasses>>,
    spectrum_compare: Option<Arc<spectrum_compare::StampedCompare>>,
    last_spectrum_compare: Option<(u64, i64)>,
    meter_run_summary: Option<Arc<meter_run_summary::StampedRun>>,
    last_meter_run_summary: Option<meter_run_summary::Receipt>,
    meter_detail_prefs: Option<Arc<meter_detail::StampedPrefs>>,
    meter_pre_needle: Option<Arc<meter_pre_needle::Stamp>>,
    time_pair_proof: Option<Arc<time_pair_proof::StampedTimePair>>,
    time_sharp: Option<Arc<time_sharp::Stamp>>,
    sharp_state: time_sharp::SharpState,
    sharp_needle: Option<Arc<time_sharp::Stamp>>,
    spectrum_marks: Option<Arc<spectrum_marks::StampedMarks>>,
    spectrum_psb: Option<Arc<spectrum_psb::StampedPsb>>,
    last_spectrum_psb: Option<spectrum_psb::Receipt>,
    spectrum_low_peaks: Option<Arc<spectrum_low_peaks::StampedLowPeaks>>,
    last_spectrum_low_peaks: Option<(u64, u32, i64)>,
    opened: Option<u64>,
    touched: Option<u64>,
    view: Option<WatchView>,
    cause: Cause,
    request_window: Option<reverse::Window>,
    request_owner: Option<request::Target>,
    blind: bool,
}

#[derive(Default)]
pub struct WatchMetadata {
    inner: Mutex<Arc<Metadata>>,
    blind_barrier: AtomicBool,
    format_scope: std::sync::atomic::AtomicU64,
    local_view_edits: reverse_publication::LocalEdits,
    reverse_enabled: AtomicBool,
    shared_reverse_permission: permission::SharedPermission,
    #[cfg(test)]
    request_probe_count: std::sync::atomic::AtomicUsize,
    #[cfg(test)]
    request_reader_count: std::sync::atomic::AtomicUsize,
    reverse: Mutex<reverse::Reverse>,
    fast_vu: fast_vu::LiveVu,
}
impl WatchMetadata {
    /// Non-audio producer only; omit or retire observations that do not belong to this owner.
    pub fn set_playback_passes(&self, pass: Option<Arc<PlaybackPasses>>) {
        if let Ok(mut current) = self.inner.lock() {
            Arc::make_mut(&mut current).playback_passes = pass;
        }
    }

    pub fn set_name(&self, input: Option<&str>) {
        let name = input.and_then(sanitize_track_name);
        if let Ok(mut current) = self.inner.lock() {
            Arc::make_mut(&mut current).name = name;
        }
    }

    /// Non-audio producer preference; independent of editor, Hold and requests.
    pub fn set_measurement(&self, measurement: Option<Measurement>) {
        if let Ok(mut current) = self.inner.lock() {
            if current.measurement != measurement {
                Arc::make_mut(&mut current).measurement = measurement;
            }
        }
    }

    /// Non-audio producer only. None clears the optional Watch Reference field.
    pub fn set_reference_lu(&self, observation: Option<ReferenceLu>) {
        if let Ok(mut current) = self.inner.lock() {
            if current.reference_lu != observation {
                let row = Arc::make_mut(&mut current);
                let same_source = row
                    .reference_lu
                    .as_ref()
                    .zip(observation.as_ref())
                    .is_some_and(|(old, next)| old.same_source(next));
                if !same_source {
                    // Retire in the published row, not just the display cache.
                    // A tick between setters must never re-admit the old C data.
                    row.reference_compare = None;
                    // Cue needle uses the metric selection's own revision namespace.
                    // A changed Reference owner still invalidates its old receipt.
                    row.sharp_needle = None;
                    row.meter_pre_needle = None; // POST projection of the same Reference selection.
                    row.reference_lu_detail = None;
                    row.reference_state = None;
                    row.reference_match = None;
                    row.reference_version_state = None;
                    row.reference_meters = None;
                    row.reference_series = reference_series::SeriesState::default();
                }
                row.reference_lu = observation;
            }
        }
    }

    /// Non-audio, local producer. A different or absent RLU revision cannot admit C facts.
    pub fn set_reference_compare(&self, observation: Option<ReferenceCompare>) {
        if let Ok(mut current) = self.inner.lock() {
            let observation = observation.filter(|compare| {
                current
                    .reference_lu
                    .as_ref()
                    .is_some_and(|lu| lu.revision() == compare.reference_revision)
            });
            if current.reference_compare != observation {
                Arc::make_mut(&mut current).reference_compare = observation;
            }
        }
    }

    /// Local message-thread producer. Wrong ownership/revision revokes instead of retaining.
    pub fn set_reference_meters(&self, observation: Option<ReferenceMeters>) -> bool {
        let Ok(mut current) = self.inner.lock() else {
            return false;
        };
        let valid = observation.as_ref().is_none_or(|value| {
            current
                .reference_lu
                .as_ref()
                .is_some_and(|lu| lu.revision() == value.reference_revision)
        });
        if !valid || observation.is_none() {
            if current.reference_meters.is_some() {
                Arc::make_mut(&mut current).reference_meters = None;
            }
            return valid;
        }
        Arc::make_mut(&mut current).reference_meters =
            observation.map(|value| Arc::new(reference_wire_parts::StampedMeters::new(value)));
        true
    }

    /// Whole immutable B snapshot, admitted only for today's Reference owner/revision.
    pub fn set_reference_balance(&self, value: Option<ReferenceBalance>) -> bool {
        let Ok(mut current) = self.inner.lock() else {
            return false;
        };
        let revision = current.reference_lu.as_ref().map(ReferenceLu::revision);
        Arc::make_mut(&mut current).reference_series.set_balance(
            value,
            revision,
            std::time::Instant::now(),
        )
    }

    /// Bounded V input fragment. The read side sees only a complete group.
    pub fn set_reference_version(&self, value: Option<ReferenceVersionPart>) -> bool {
        let Ok(mut current) = self.inner.lock() else {
            return false;
        };
        let revision = current.reference_lu.as_ref().map(ReferenceLu::revision);
        Arc::make_mut(&mut current).reference_series.set_version(
            value,
            revision,
            std::time::Instant::now(),
        )
    }

    pub fn set_window(&self, opened: Option<u64>, view: Option<WatchView>) {
        self.set_link_window(opened, None, view, Cause::Host, false);
    }

    pub fn set_link_window(
        &self,
        opened: Option<u64>,
        touched: Option<u64>,
        view: Option<WatchView>,
        cause: Cause,
        blind: bool,
    ) {
        if blind {
            // Hide on entry even while the ordinary metadata lock is contended.
            self.blind_barrier.store(true, Ordering::Release);
        }
        let _local_edit = self.local_view_edits.begin();
        if let Ok(mut current) = self.inner.lock() {
            let row = Arc::make_mut(&mut current);
            let preserve_request_origin = !blind
                && !row.blind
                && cause == Cause::Host
                && matches!(row.cause, Cause::Request(_))
                && opened.is_some()
                && row.opened == opened
                && view.is_some()
                && row.view == view
                && self.reverse_enabled.load(Ordering::Acquire)
                && self
                    .reverse
                    .lock()
                    .is_ok_and(|state| state.owns_request_origin(row));
            if blind || row.opened != opened {
                row.reference_state = None;
                row.reference_match = None;
                row.reference_version_state = None;
                row.reference_lu_detail = None;
            }
            if blind || row.opened != opened || row.view != view {
                row.spectrum_compare = None;
                row.chain_ab = None;
                row.time_pair_proof = None;
                row.clear_time_sharp();
                row.sharp_needle = None;
                row.meter_run_summary = None;
                row.meter_detail_prefs = None;
                row.meter_pre_needle = None;
                row.spectrum_marks = None;
                row.spectrum_psb = None;
                row.spectrum_low_peaks = None;
            }
            row.opened = opened;
            row.touched = opened.and(touched);
            row.view = opened.and(view);
            if !preserve_request_origin {
                row.cause = cause;
                row.request_window = None;
                row.request_owner = None;
            }
            row.blind = blind;
            if !blind {
                self.blind_barrier.store(false, Ordering::Release);
            }
        }
    }
}

struct Frame<'a> {
    playback_passes: Option<(&'a PlaybackPasses, u64)>,
    mix_display: Option<&'a mix_display::Cached>,
    name: Option<&'a str>,
    measurement: Option<Measurement>,
    channels: usize,
    sampled_at_ms: Option<u64>,
    levels: Option<&'a [Option<f64>]>,
    facts: crate::meter_session::WatchLevelFacts,
    opened: Option<u64>,
    touched: Option<u64>,
    view: Option<(WatchView, Cause)>,
    blind: bool,
}

#[derive(Clone, Copy)]
struct Registration {
    name: &'static str,
    cap: &'static str,
    max: usize,
    // The registry is highest priority first, making the last selected facet the first dropped.
    hidden: fn(&Frame<'_>) -> bool,
    build: for<'a> fn(&Frame<'a>) -> Option<Facet<'a>>,
}

const FACETS: &[Registration] = &[
    Registration {
        name: "meter_display",
        cap: "meter_display/1",
        max: 2048,
        hidden: |_| false,
        build: meter_display::facet,
    },
    Registration {
        name: "view",
        cap: "view/1",
        max: 512,
        hidden: |f| f.blind,
        build: view::facet,
    },
    Registration {
        name: "context",
        cap: "context/1",
        max: 96,
        hidden: |_| false,
        build: context::facet,
    },
    Registration {
        name: "focus",
        cap: "focus/1",
        max: 256,
        hidden: |_| false,
        build: focus::facet,
    },
    Registration {
        name: "mix_display",
        cap: "mix_display/1",
        max: MIX_DISPLAY_MAX_BYTES,
        hidden: |_| false,
        build: mix_display::facet,
    },
];

enum FacetBody<'a> {
    Meter(meter_display::Wire<'a>),
    View(view::Wire),
    Context(context::Wire),
    Focus(focus::Wire),
    MixDisplay(&'a mix_display::Cached),
    #[cfg(test)]
    Synthetic(serde_json::Value),
}

struct Facet<'a> {
    semantic: String,
    body: FacetBody<'a>,
}

impl<'a> Facet<'a> {
    fn new(semantic: impl Serialize, body: FacetBody<'a>) -> Option<Self> {
        Some(Self {
            semantic: serde_json::to_string(&semantic).ok()?,
            body,
        })
    }
}

impl FacetBody<'_> {
    fn render(self, seq: u64) -> Option<String> {
        match self {
            Self::Meter(mut wire) => {
                wire.seq = seq;
                serde_json::to_string(&wire).ok()
            }
            Self::View(mut wire) => {
                wire.seq = seq;
                serde_json::to_string(&wire).ok()
            }
            Self::Context(mut wire) => {
                wire.seq = seq;
                serde_json::to_string(&wire).ok()
            }
            Self::Focus(mut wire) => {
                wire.seq = seq;
                serde_json::to_string(&wire).ok()
            }
            Self::MixDisplay(cached) => cached.render(seq),
            #[cfg(test)]
            Self::Synthetic(mut wire) => {
                wire["seq"] = seq.into();
                serde_json::to_string(&wire).ok()
            }
        }
    }
}

#[derive(Clone, Default)]
struct FacetState {
    semantic: Option<String>,
    seq: u64,
}

#[cfg(test)]
#[path = "../watch_meter_wire_tests.rs"]
mod old_tests;
#[cfg(test)]
mod path_name_tests;
#[cfg(test)]
mod request_contract_fixture;
#[cfg(test)]
mod tests;
