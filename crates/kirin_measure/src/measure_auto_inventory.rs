//! Non-RT AUTO inventory. A plan is not capture authority and carries no fake results.
use std::num::NonZeroU32;

use crate::measure_result_owner::MeasureTicket;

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

impl AutoItem {
    /// Map every inventory variant without relying on its numeric discriminant.
    /// An empty candidate list requires a qualified analyzer/basis, not a
    /// synthetic scalar or placeholder unit.
    pub const fn metadata(self) -> AutoItemMetadata {
        let (family_id, ja, en, candidate_metrics): (_, _, _, &'static [AutoMetricMetadata]) =
            match self {
                Self::FrequencyLevel => (
                    "frequency_level",
                    "周波数・レベル",
                    "Frequency and level",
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
                    "静的入出力特性",
                    "Static transfer",
                    &[
                        auto_metric!(
                            "static_output_rms",
                            Dbfs,
                            "出力実効レベル",
                            "Output RMS level",
                            false
                        ),
                        auto_metric!("static_gain", Decibels, "静的ゲイン", "Static gain", false),
                    ],
                ),
                Self::AttackAndRelease => (
                    "attack_and_release",
                    "アタック・リリース",
                    "Attack and release",
                    &[],
                ),
                Self::Distortion => ("distortion", "歪み", "Distortion", &[]),
                Self::Aliasing => ("aliasing", "折り返し成分", "Aliasing", &[]),
                Self::Stereo => ("stereo", "ステレオ特性", "Stereo characteristics", &[]),
                Self::Hardware => ("hardware", "実機測定", "Hardware measurement", &[]),
                Self::Decay => ("decay", "減衰", "Decay", &[]),
                Self::ProcessingLoad => (
                    "processing_load",
                    "処理負荷",
                    "Processing load",
                    &[
                        auto_metric!(
                            "processing_load_median",
                            Milliseconds,
                            "処理時間（中央値）",
                            "Processing time (median)",
                            false
                        ),
                        auto_metric!(
                            "processing_load_p99",
                            Milliseconds,
                            "処理時間（99パーセンタイル）",
                            "Processing time (99th percentile)",
                            false
                        ),
                        auto_metric!(
                            "processing_budget_median",
                            Percent,
                            "処理時間枠の使用率（中央値）",
                            "Processing budget usage (median)",
                            false
                        ),
                        auto_metric!(
                            "processing_budget_p99",
                            Percent,
                            "処理時間枠の使用率（99パーセンタイル）",
                            "Processing budget usage (99th percentile)",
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
