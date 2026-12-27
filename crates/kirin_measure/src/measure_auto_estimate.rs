//! Expected wall time of an AUTO list, from the measured cost of one take: the
//! body and 85 ms mark, about 0.5 s of quiet observation and handover, then a
//! 2 s return window on the first take of each waveform and about 1.1 s on its
//! repeats. A forecast only; it never changes what a take must prove.
use super::{Advance, Cell, Family};

/// Which fixed list one press measures. Not part of the saved file: `plan`
/// there already lists every cell.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub enum AutoPlan {
    #[default]
    Quick,
    Full,
}
impl AutoPlan {
    pub fn from_wire(value: u32) -> Option<Self> {
        match value {
            0 => Some(Self::Quick),
            1 => Some(Self::Full),
            _ => None,
        }
    }
}
/// Full never adds points beyond this.
pub const FULL_LIMIT_SECONDS: f64 = 30.0 * 60.0;
// The calibrated fixed list is about 1809 s after FOLD lead/tail margins.
// Allow that fixed list without expanding the optional refinement budget.
pub const FIXED_LIST_LIMIT_SECONDS: f64 = 1815.0;
/// Kept free for items a later version adds to the fixed list. The three low
/// takes have used 64 s of the original 92 s, so the same refinements still fit.
const RESERVE_SECONDS: f64 = 10.0 * 9.2 - 64.0;
const HANDOVER: f64 = 0.52 + 4096.0 / 48_000.0;
const FIRST_RETURN: f64 = 2.0;
const REPEAT_RETURN: f64 = 1.1;
/// Presentation estimate only. The actual capture still owns its own quiet
/// proof. The observed tail ends at the last nonquiet sample; the subsequent
/// quiet interval and an unknown block phase can consume the remaining window.
pub fn observed_repeat_return_seconds(rate: u32, block: u32, delay: u32, tail: i64) -> Option<f64> {
    if !(8000..=384000).contains(&rate) || block == 0 || block > 4096 || tail < 0 {
        return None;
    }
    let rate = i64::from(rate);
    let quiet = (rate + rate / 10 + i64::from(delay)).max(tail.checked_add(rate / 4)?);
    let frames = tail
        .checked_add(quiet)?
        .checked_add(i64::from(block - 1))?
        .min(2 * rate);
    Some((frames as f64 / rate as f64).clamp(REPEAT_RETURN, FIRST_RETURN))
}

const LADDER: f64 = 22.0; // the seven safety pilots and their two presses
/// What a real host was seen to take against the planning sum: QUICK ran in
/// 6 min 11 s (Sonar on Windows, 2026-12-22) where the waits above add up to
/// 391 s. Only the QUICK forecast uses this. FULL keeps the planning sum, which
/// also decides how many points it holds, until a measured FULL run is in.
const QUICK_SEEN_PACE: f64 = 371.0 / 391.0;

fn seen_pace(plan: AutoPlan) -> f64 {
    match plan {
        AutoPlan::Quick => QUICK_SEEN_PACE,
        AutoPlan::Full => 1.0,
    }
}

fn body_seconds(cell: Cell) -> f64 {
    // Nominal planning/capacity budget: same frame arithmetic as the live
    // forecast, at 48 kHz. CPU is passive and cost() still returns zero.
    presented_frames(cell, 48_000)
        .filter(|&frames| frames != 0)
        .map_or(1.0, |frames| frames as f64 / 48_000.0)
}

fn cell_seconds(cell: Cell, body: f64, full_return: bool) -> f64 {
    let repeats = cell.repeats() as f64;
    // Six-take history cells use two waveforms, each proved in full once.
    let first = (repeats / 3.0).ceil();
    let repeat_return = if full_return {
        FIRST_RETURN
    } else {
        REPEAT_RETURN
    };
    repeats * (body + HANDOVER) + first * FIRST_RETURN + (repeats - first) * repeat_return
}

impl super::AutoSession {
    /// Planned time of every item not finished yet, the one under way included.
    /// A forecast for the screen; it never ends or extends a measurement.
    pub fn remaining_seconds(&self) -> f64 {
        self.remaining_seconds_with_full_return(false)
    }

    /// Include a measured repeat-return budget in the presentation only.
    /// Retain the historical estimate before the first observation. Do not
    /// multiply extra physical return time by the empirical Quick pace.
    pub fn remaining_seconds_with_observed_return(&self, observed: Option<f64>) -> f64 {
        let base = self.remaining_seconds();
        let Some(observed) = observed.filter(|x| x.is_finite()) else {
            return base;
        };
        if self.state != Advance::More {
            return 0.0;
        }
        let extra = observed.clamp(REPEAT_RETURN, FIRST_RETURN) - REPEAT_RETURN;
        base + self.queue.get(self.cursor..).map_or(0.0, |cells| {
            cells
                .iter()
                .filter(|&&c| {
                    c != Cell::Single(Family::Cpu)
                        && presented_frames(c, self.context.sample_rate).is_some()
                })
                .map(|c| {
                    let repeats = c.repeats() as f64;
                    (repeats - (repeats / 3.0).ceil()) * extra
                })
                .sum::<f64>()
        })
    }

    /// For an already observed full-only tail. A forecast, not capture authority.
    pub fn remaining_seconds_with_full_return(&self, full_return: bool) -> f64 {
        if self.state != Advance::More {
            return 0.0;
        }
        self.queue.get(self.cursor..).map_or(0.0, |cells| {
            presentation_tail_seconds(
                self.plan,
                cells,
                self.context.sample_rate,
                self.context.buffer_frames,
                full_return,
            )
        })
    }
}

// Presentation only. Do not alter the nominal refinement budget, safety cap,
// source waveform, admission or the measured Quick pace.
fn presented_frames(cell: Cell, rate: u32) -> Option<u64> {
    use self::Family::*;
    use crate::measure_probe_signal::{
        program::{fold_margin, low},
        RESPONSE_FRAMES, SYNC_FRAMES,
    };
    if !(8_000..=384_000).contains(&rate) {
        return None;
    }
    if let Cell::Gain(_, level)
    | Cell::HistoryGain(_, level)
    | Cell::Static(level)
    | Cell::HistoryStatic(level) = cell
    {
        if !(-12000..=0).contains(&level) {
            return None;
        }
    }
    let r = u64::from(rate);
    let n = match cell {
        Cell::Gain(x, _) | Cell::HistoryGain(x, _) => {
            let hz = (20. * 2_f64.powf(f64::from(x) / 6.)).min(20000.).round();
            if hz > f64::from(rate) * 0.45 {
                return None;
            }
            if matches!(cell, Cell::HistoryGain(..)) {
                3 * r
            } else {
                r
            }
        }
        Cell::Static(_) => r * u64::from(cell.ordinary_level_dwell_seconds()),
        Cell::HistoryStatic(_) => 3 * r,
        Cell::Single(family) => match family {
            Cpu => 0,
            Safety => {
                if !rate.is_multiple_of(5) {
                    return None;
                }
                r / 5
            }
            Sync => u64::from(SYNC_FRAMES),
            Sweep | HarmonicSweep | Left | Right | Mid | Side => u64::from(RESPONSE_FRAMES),
            Pink | Loudness => 4 * r,
            AttackRelease => 6 * r,
            Step | NoiseFloor | TruePeakPair | Hardware => r,
            Smpte | TwinTone => {
                use crate::measure_purpose_plan::imd::ImdDesignRecipe;
                let kind = if family == Smpte {
                    ImdDesignRecipe::LowHighSidebands
                } else {
                    ImdDesignRecipe::ClosePairDifference
                };
                kind.prepare(rate, rate, -18.).ok()?;
                r
            }
            Burst => {
                if !r.is_multiple_of(100) {
                    return None;
                }
                2 * (r / 10) + r / 100
            }
            Harmonics18 | Harmonics6 | Thdn => {
                u64::from(crate::measure_offline::harmonic_temporal::harmonic_capture_frames(rate))
            }
            TruePeak => 10 * ((r + 5) / 10),
            Alias => (fold_margin::dwell_frames(rate)? * fold_margin::DWELLS) as u64,
            LowHarmonics => low::harmonic_parts(rate)[4].all.end as u64,
            LowModulation => {
                if (low::HIGH_HZ + low::LOW_HZ) * 2 >= rate {
                    return None;
                }
                low::modulation_parts(rate)[2].all.end as u64
            }
            LowStep => low::step_parts(rate)[2].end as u64,
        },
    };
    Some(n)
}
fn presented_cell_seconds(cell: Cell, rate: u32, buffer: u32, full_return: bool) -> Option<f64> {
    if !(32..=4096).contains(&buffer) {
        return None;
    }
    let n = presented_frames(cell, rate)?;
    if n == 0 {
        return Some(0.);
    }
    let sync = if matches!(cell, Cell::Single(Family::Safety | Family::Sync)) {
        0
    } else {
        4096
    };
    let frames = n + sync;
    let rounded = frames.div_ceil(u64::from(buffer)) * u64::from(buffer);
    let repeats = cell.repeats() as f64;
    let first = (repeats / 3.).ceil();
    let ret = if full_return {
        FIRST_RETURN
    } else {
        REPEAT_RETURN
    };
    Some(
        repeats * (rounded as f64 / f64::from(rate) + 0.52)
            + first * FIRST_RETURN
            + (repeats - first) * ret,
    )
}
fn presentation_tail_seconds(
    plan: AutoPlan,
    cells: &[Cell],
    rate: u32,
    buffer: u32,
    full_return: bool,
) -> f64 {
    // A source that cannot be planned contributes no fictional one-second body.
    // Its actual unavailable reason remains with the existing item coordinator.
    cells
        .iter()
        .filter_map(|&cell| presented_cell_seconds(cell, rate, buffer, full_return))
        .sum::<f64>()
        * seen_pace(plan)
}

/// Planned time of a list tail. Body lengths are kept for the process: a run
/// asks once per finished item, and resolving a waveform is not free.
#[cfg(test)]
fn tail_seconds(plan: AutoPlan, cells: &[Cell], full_return: bool) -> f64 {
    static BODIES: std::sync::Mutex<BodyCache> = std::sync::Mutex::new(Vec::new());
    let mut known = BODIES.lock().map(|k| k.clone()).unwrap_or_default();
    let before = known.len();
    let total = cost(cells, &mut known, full_return) * seen_pace(plan);
    if known.len() > before {
        if let Ok(mut kept) = BODIES.lock() {
            *kept = known;
        }
    }
    total
}

type BodyCache = Vec<((Cell, u32), f64)>;

/// Body length is constant within a recipe family and dwell class.
fn cost(cells: &[Cell], known: &mut BodyCache, full_return: bool) -> f64 {
    cells
        .iter()
        .map(|&cell| {
            if cell == Cell::Single(Family::Cpu) {
                return 0.0;
            }
            let key = (cell.family_key(), cell.ordinary_level_dwell_seconds());
            let body = match known.iter().find(|(k, _)| *k == key) {
                Some((_, body)) => *body,
                None => {
                    let body = body_seconds(cell);
                    known.push((key, body));
                    body
                }
            };
            cell_seconds(cell, body, full_return)
        })
        .sum()
}

pub fn plan_seconds(plan: AutoPlan, calibrated: bool) -> f64 {
    let cells = super::refinement::initial(plan, calibrated);
    (LADDER + cost(&cells, &mut Vec::new(), false)) * seen_pace(plan)
}

/// The refinement's own order, cut before the first cell that would pass the limit.
pub(super) fn within_limit(plan: AutoPlan, queue: &[Cell], extra: Vec<Cell>) -> Vec<Cell> {
    if plan != AutoPlan::Full {
        return Vec::new();
    }
    let mut known = Vec::new();
    let mut total = LADDER + cost(queue, &mut known, false);
    extra
        .into_iter()
        .take_while(|&cell| {
            total += cost(&[cell], &mut known, false);
            total <= FULL_LIMIT_SECONDS - RESERVE_SECONDS
        })
        .collect()
}

// Continuing a stopped list. The safety capture is its first item.
impl super::AutoSession {
    pub fn run_id(&self) -> std::num::NonZeroU64 {
        self.context.run
    }
    /// Items the list has passed, measured or not.
    pub fn passed(&self) -> usize {
        self.cursor
    }
    pub fn can_resume(&self) -> bool {
        self.state == super::Advance::More && self.cursor >= 2 && self.cursor < self.queue.len()
    }
    /// The interrupted item starts again from its first take, on a new clock.
    pub fn resume(&mut self) {
        self.inflight = None;
        self.last_span = None;
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn the_time_left_shrinks_to_nothing_and_never_differs_from_the_whole_plan() {
        for plan in [AutoPlan::Quick, AutoPlan::Full] {
            let cells = super::super::refinement::initial(plan, false);
            let whole = tail_seconds(plan, &cells, false) + LADDER * seen_pace(plan);
            assert!((whole - plan_seconds(plan, false)).abs() < 1.0e-6);
            let mut left = f64::INFINITY;
            for done in 0..=cells.len() {
                let now = tail_seconds(plan, &cells[done..], false);
                assert!(now <= left, "{plan:?} {done}: {now} after {left}");
                left = now;
            }
            assert_eq!(left, 0.0);
        }
    }
    #[test]
    fn observed_long_tail_changes_forecast_only_for_ordinary_repeats() {
        let cells = [
            Cell::Single(Family::Cpu),
            Cell::Gain(14, -2400),
            Cell::HistoryGain(14, -2400),
        ];
        let extra = tail_seconds(AutoPlan::Full, &cells, true)
            - tail_seconds(AutoPlan::Full, &cells, false);
        let expected: f64 = cells[1..]
            .iter()
            .map(|cell| {
                let all = cell.repeats() as f64;
                (all - (all / 3.0).ceil()) * (FIRST_RETURN - REPEAT_RETURN)
            })
            .sum();
        assert!((extra - expected).abs() < 1.0e-6);
        assert!(extra > 0.0);
        assert_eq!(tail_seconds(AutoPlan::Full, &[], true), 0.0);
        assert_eq!(tail_seconds(AutoPlan::Full, &[cells[0]], true), 0.0);
    }

    #[test]
    fn both_lists_stay_inside_their_time_and_extras_stop_at_thirty_minutes() {
        let quick = plan_seconds(AutoPlan::Quick, false);
        let full = plan_seconds(AutoPlan::Full, false);
        // A calibrated loopback adds the hardware item to both lists.
        let calibrated = plan_seconds(AutoPlan::Full, true);
        println!("quick {quick:.0} s, full {full:.0} s, calibrated full {calibrated:.0} s");
        assert!(
            calibrated >= full && calibrated <= FIXED_LIST_LIMIT_SECONDS,
            "{calibrated}"
        );
        // Quick stays within 6 min 30 s; trimming its gain frequencies toward
        // 6 minutes waits for a measured run on a real host.
        assert!(quick > 240.0 && quick <= 390.0, "{quick}");
        assert!(full > 1200.0 && full <= FIXED_LIST_LIMIT_SECONDS, "{full}");
        let queue = super::super::refinement::initial(AutoPlan::Full, false);
        let many = vec![Cell::HistoryGain(34, -1800); 500];
        let added = within_limit(AutoPlan::Full, &queue, many.clone());
        assert!(added.len() < many.len());
        let mut all = queue.clone();
        let cap = if added.is_empty() {
            FIXED_LIST_LIMIT_SECONDS
        } else {
            FULL_LIMIT_SECONDS
        };
        all.extend(added);
        assert!(LADDER + cost(&all, &mut Vec::new(), false) <= cap);
        assert!(within_limit(AutoPlan::Quick, &queue, many).is_empty());
    }

    #[test]
    fn static_dwell_forecast_splits_the_cache_and_accounts_for_added_points() {
        let quiet = Cell::Static(-1501);
        let loud = Cell::Static(-1500);
        let long_count = |plan, calibrated| {
            super::super::refinement::initial(plan, calibrated)
                .into_iter()
                .filter(|c| c.ordinary_level_dwell_seconds() == 2)
                .count()
        };
        assert_eq!(long_count(AutoPlan::Quick, false), 3);
        assert_eq!(long_count(AutoPlan::Full, false), 6);
        assert_eq!(long_count(AutoPlan::Full, true), 6);
        assert_eq!(body_seconds(quiet), 1.0);
        assert_eq!(body_seconds(loud), 2.0);

        let separate = cell_seconds(quiet, 1.0, false) + cell_seconds(loud, 2.0, false);
        for pair in [[quiet, loud], [loud, quiet]] {
            let mut cache = Vec::new();
            assert!((cost(&pair, &mut cache, false) - separate).abs() < 1.0e-9);
            assert_eq!(cache.len(), 2);
        }
        // The same two dwell classes are charged to a tail after continuation.
        assert!((tail_seconds(AutoPlan::Full, &[quiet, loud], false) - separate).abs() < 1.0e-9);
        assert!(
            (tail_seconds(AutoPlan::Full, &[loud], false) - cell_seconds(loud, 2.0, false)).abs()
                < 1.0e-9
        );

        let extras = vec![quiet, loud];
        let added = within_limit(AutoPlan::Full, &[], extras.clone());
        assert_eq!(added, extras);
        assert!((cost(&added, &mut Vec::new(), false) - separate).abs() < 1.0e-9);
        // A strict reserve remains optional capacity, not extra base-plan time.
        for calibrated in [false, true] {
            let queue = super::super::refinement::initial(AutoPlan::Full, calibrated);
            assert!(within_limit(AutoPlan::Full, &queue, extras.clone()).is_empty());
            let predicted = plan_seconds(AutoPlan::Full, calibrated);
            assert!(predicted <= FIXED_LIST_LIMIT_SECONDS, "{predicted:.3}");
        }
    }
}

#[cfg(test)]
#[path = "observed_return_forecast_tests.rs"]
mod observed_return_tests;

#[cfg(test)]
#[path = "measure_auto_estimate_n1865_tests.rs"]
mod n1865_tests;
