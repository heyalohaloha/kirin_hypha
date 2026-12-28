//! Non-RT AUTO inventory. A plan is not capture authority and carries no fake results.
use std::num::NonZeroU32;

#[path = "measure_auto_recipe_ledger.rs"]
pub mod recipe_ledger;
pub use crate::measure_analysis::measure_low_band_auto_plan as low_band_plan;

use crate::{
    measure_auto_grid::{AutoGainGrid, RefinementPoint},
    measure_result_owner::MeasureTicket,
};

#[repr(usize)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum AutoItem {
    FrequencyLevel,
    PhaseAndGroupDelay,
    Impulse,
    StaticTransfer,
    AttackAndRelease,
    Distortion,
    Aliasing,
    Stereo,
    Hardware,
    Decay,
    ProcessingLoad,
}

/// Proposed M01 registry. Family IDs group the bilingual UI; only metric
/// IDs go into MeasureDocument v1. This registry does not publish a result.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct AutoItemMetadata {
    pub family_id: &'static str,
    pub ja: &'static str,
    pub en: &'static str,
    pub candidate_metrics: &'static [AutoMetricMetadata],
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct AutoMetricMetadata {
    pub id: &'static str,
    pub unit: AutoMetricUnit,
    pub ja: &'static str,
    pub en: &'static str,
    /// Existing persisted spelling from v1 reader/fixtures, not proof that
    /// the live AUTO producer currently emits it.
    pub legacy_v1_spelling: bool,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum AutoMetricUnit {
    Decibels,
    Dbfs,
    Radians,
    Seconds,
    Milliseconds,
    Percent,
}

impl AutoMetricUnit {
    pub const fn v1_spelling(self) -> &'static str {
        match self {
            Self::Decibels => "dB",
            Self::Dbfs => "dBFS",
            Self::Radians => "rad",
            Self::Seconds => "s",
            Self::Milliseconds => "ms",
            Self::Percent => "%",
        }
    }
}

macro_rules! auto_metric {
    ($id:literal, $unit:ident, $ja:literal, $en:literal, $legacy:literal) => {
        AutoMetricMetadata {
            id: $id,
            unit: AutoMetricUnit::$unit,
            ja: $ja,
            en: $en,
            legacy_v1_spelling: $legacy,
        }
    };
}

/// SOUND-only vocabulary; this does not add AUTO stages or persisted legacy fields.
pub const SOUND_CONTRAST_METRICS: [AutoMetricMetadata; 2] = [
    auto_metric!(
        "spectral_contrast",
        Decibels,
        "コントラスト",
        "Contrast",
        false
    ),
    auto_metric!(
        "loudness_share",
        Percent,
        "ラウドネスへの寄与",
        "Contribution to loudness",
        false
    ),
];

impl AutoItem {
    /// Map every inventory variant without relying on its numeric discriminant.
    /// An empty candidate list requires a qualified analyzer/basis, not a
    /// synthetic scalar or placeholder unit.
    pub const fn metadata(self) -> AutoItemMetadata {
        let (family_id, ja, en, candidate_metrics): (_, _, _, &'static [AutoMetricMetadata]) =
            match self {
                Self::FrequencyLevel => (
                    "frequency_level",
                    "周波数ごとの音量",
                    "Level by frequency",
                    &[auto_metric!(
                        "response",
                        Decibels,
                        "周波数応答",
                        "Frequency response",
                        true
                    )],
                ),
                Self::PhaseAndGroupDelay => (
                    "phase_and_group_delay",
                    "位相・群遅延",
                    "Phase and group delay",
                    &[
                        auto_metric!("phase", Radians, "位相", "Phase", false),
                        auto_metric!("group_delay", Seconds, "群遅延", "Group delay", false),
                    ],
                ),
                Self::Impulse => ("impulse", "インパルス応答", "Impulse response", &[]),
                Self::StaticTransfer => (
                    "static_transfer",
                    "コンプの効き方の線",
                    "Compression curve",
                    &[
                        auto_metric!(
                            "static_output_rms",
                            Dbfs,
                            "出力の平均的なレベル（RMS）",
                            "Output level (RMS)",
                            false
                        ),
                        auto_metric!(
                            "static_gain",
                            Decibels,
                            "入力から出力へのレベル変化",
                            "Input-to-output level change",
                            false
                        ),
                    ],
                ),
                Self::AttackAndRelease => (
                    "attack_and_release",
                    "アタック・リリース",
                    "Attack and release",
                    &[],
                ),
                Self::Distortion => ("distortion", "歪み", "Distortion", &[]),
                Self::Aliasing => ("aliasing", "エイリアシング", "Aliasing", &[]),
                Self::Stereo => ("stereo", "左右の音", "Left and right", &[]),
                Self::Hardware => ("hardware", "アウトボード", "Outboard", &[]),
                Self::Decay => ("decay", "残響", "Reverb", &[]),
                Self::ProcessingLoad => (
                    "processing_load",
                    "処理の重さ（CPU）",
                    "Processing load (CPU)",
                    &[
                        auto_metric!(
                            "processing_load_median",
                            Milliseconds,
                            "処理にかかった時間（中央値）",
                            "Processing time (median)",
                            false
                        ),
                        auto_metric!(
                            "processing_load_p99",
                            Milliseconds,
                            "処理にかかった時間（99パーセンタイル）",
                            "Processing time (99th percentile)",
                            false
                        ),
                        auto_metric!(
                            "processing_budget_median",
                            Percent,
                            "使える処理時間に占める割合（中央値）",
                            "Share of available processing time (median)",
                            false
                        ),
                        auto_metric!(
                            "processing_budget_p99",
                            Percent,
                            "使える処理時間に占める割合（99パーセンタイル）",
                            "Share of available processing time (99th percentile)",
                            false
                        ),
                    ],
                ),
            };
        AutoItemMetadata {
            family_id,
            ja,
            en,
            candidate_metrics,
        }
    }
}

pub const AUTO_ORDER: [AutoItem; 11] = [
    AutoItem::FrequencyLevel,
    AutoItem::PhaseAndGroupDelay,
    AutoItem::Impulse,
    AutoItem::StaticTransfer,
    AutoItem::AttackAndRelease,
    AutoItem::Distortion,
    AutoItem::Aliasing,
    AutoItem::Stereo,
    AutoItem::Hardware,
    AutoItem::Decay,
    AutoItem::ProcessingLoad,
];

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum AutoItemState {
    NotPlanned,
    Uncalibrated,
    Planned { evaluated: u32, planned: NonZeroU32 },
    Observed { points: NonZeroU32 },
}

pub struct AutoInventory {
    ticket: MeasureTicket,
    rows: [AutoItemState; AUTO_ORDER.len()],
    closed: bool,
    static_refinement_reserved: bool,
}

impl AutoInventory {
    /// No approved hardware bridge is connected at this boundary. Even an
    /// accidental count supplied by the caller cannot schedule hardware.
    /// Other counts must come from the caller's actual observation plan.
    pub fn without_hardware(
        ticket: MeasureTicket,
        counts: [Option<NonZeroU32>; AUTO_ORDER.len()],
    ) -> Self {
        let mut rows = counts.map(|count| match count {
            Some(planned) => AutoItemState::Planned {
                evaluated: 0,
                planned,
            },
            None => AutoItemState::NotPlanned,
        });
        rows[AutoItem::Hardware as usize] = AutoItemState::Uncalibrated;
        Self {
            ticket,
            rows,
            closed: false,
            static_refinement_reserved: false,
        }
    }

    /// Counts record observed points, not successful documents. Retrying the
    /// same accounting update is harmless; stale updates cannot replace data.
    pub fn observe(&mut self, ticket: MeasureTicket, item: AutoItem, evaluated: u32) -> bool {
        if self.closed || ticket != self.ticket {
            return false;
        }
        let row = &mut self.rows[item as usize];
        if let AutoItemState::Observed { points } = *row {
            return evaluated == points.get();
        }
        let AutoItemState::Planned {
            evaluated: previous,
            planned,
        } = *row
        else {
            return false;
        };
        if evaluated < previous || evaluated > planned.get() {
            return false;
        }
        *row = if evaluated == planned.get() {
            AutoItemState::Observed { points: planned }
        } else {
            AutoItemState::Planned { evaluated, planned }
        };
        true
    }

    /// Reserve the deduplicated refinement points once the same run's coarse
    /// static-transfer pass is accounted for. Points remain planned (not
    /// measured); this does not emit audio or issue a new measurement ticket.
    pub fn reserve_static_refinement(
        &mut self,
        ticket: MeasureTicket,
        coarse: &AutoGainGrid,
    ) -> Option<Vec<RefinementPoint>> {
        if self.closed || self.static_refinement_reserved || ticket != self.ticket {
            return None;
        }
        let row = &mut self.rows[AutoItem::StaticTransfer as usize];
        let AutoItemState::Observed { points: completed } = *row else {
            return None;
        };
        // An independently reported progress count is not the coarse gain
        // evidence. Do not spend the one refinement reservation on a grid
        // that has not yet received all cells counted by this run.
        if coarse.observed_cells(ticket)? != usize::try_from(completed.get()).ok()? {
            return None;
        }
        let points = coarse.refinement_points(ticket)?;
        let more = u32::try_from(points.len()).ok()?;
        if more != 0 {
            let planned = NonZeroU32::new(completed.get().checked_add(more)?)?;
            *row = AutoItemState::Planned {
                evaluated: completed.get(),
                planned,
            };
        }
        self.static_refinement_reserved = true;
        Some(points)
    }

    /// Closing freezes what was observed. It is not a guarantee of valid
    /// result data, nor an instruction to stop or restart a host probe.
    pub fn close(&mut self, ticket: MeasureTicket) -> bool {
        if self.closed || ticket != self.ticket {
            return false;
        }
        self.closed = true;
        true
    }

    pub fn row(&self, ticket: MeasureTicket, item: AutoItem) -> Option<AutoItemState> {
        (ticket == self.ticket).then_some(self.rows[item as usize])
    }

    pub fn counts(&self, ticket: MeasureTicket) -> Option<(u64, u64)> {
        if ticket != self.ticket {
            return None;
        }
        Some(
            self.rows
                .iter()
                .fold((0, 0), |(done, total), row| match *row {
                    AutoItemState::Planned { evaluated, planned } => (
                        done + u64::from(evaluated),
                        total + u64::from(planned.get()),
                    ),
                    AutoItemState::Observed { points } => (
                        done + u64::from(points.get()),
                        total + u64::from(points.get()),
                    ),
                    AutoItemState::NotPlanned | AutoItemState::Uncalibrated => (done, total),
                }),
        )
    }
}

#[path = "measure_auto_session.rs"]
pub mod session;
