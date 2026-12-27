//! Detached C/V measurement on the existing A metering algorithms and publication grid.
use crate::channel_layout::ChannelLayout;
use crate::reference_board_receipt::*;
use crate::reference_board_spectrum::BoardSpectrum;
use crate::stereo_meter::{BalanceState, StereoMeter, StereoMeterSnapshot};
use crate::{MeasureEngine, MeasureResult, MeterClockStart};

const MAX_BLOCK_FRAMES: usize = 256;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum BoardPush {
    Accepted,
    Restarted,
    Stale,
    Invalid,
    Sealed,
}

struct Observation {
    end: i64,
    value: MeasureResult,
    stereo: StereoMeterSnapshot,
}

pub struct ReferenceBoardChain {
    config: BoardConfig,
    engine: MeasureEngine,
    stereo: StereoMeter,
    spectrum: BoardSpectrum,
    scratch: Vec<f64>,
    first: Option<BoardInterval>,
    last: Option<BoardInterval>,
    last_sequence: u64,
    engine_origin: u64,
    processed_origin: u64,
    exact_cells: u8,
    latest: Option<Observation>,
    sealed: bool,
    integrated: Option<BoardFact<f64>>,
}

impl ReferenceBoardChain {
    pub fn new(config: BoardConfig) -> Result<Self, String> {
        let channels = config.layout.channel_count();
        if ChannelLayout::mono_or_stereo_by_count(channels) != Some(config.layout) {
            return Err("reference board requires the native mono or stereo layout".into());
        }
        let spectrum = BoardSpectrum::new(config).map_err(|e| format!("reference FFT: {e:?}"))?;
        let mut engine = MeasureEngine::new(config.sample_rate, config.layout)?;
        engine.enable_session_summary_cache()?;
        engine.enable_content_grid(config.sample_rate);
        Ok(Self {
            config,
            engine,
            stereo: StereoMeter::new(config.sample_rate, config.layout)?,
            spectrum,
            scratch: Vec::with_capacity(MAX_BLOCK_FRAMES * channels),
            first: None,
            last: None,
            last_sequence: 0,
            engine_origin: 0,
            processed_origin: 0,
            exact_cells: 0,
            latest: None,
            sealed: false,
            integrated: None,
        })
    }

    /// Retires the prior observation, but does not admit older producer messages.
    pub fn reset(&mut self) {
        self.engine.reset();
        self.stereo.reset();
        self.spectrum.reset();
        self.engine_origin = self.engine.total_frames();
        self.processed_origin = self.engine.session_processed_frames();
        self.first = None;
        self.last = None;
        self.latest = None;
        self.exact_cells = 0;
        self.sealed = false;
        self.integrated = None;
    }

    pub fn reconfigure(&mut self, config: BoardConfig) -> Result<(), String> {
        self.reset();
        let mut replacement = Self::new(config)?;
        replacement.last_sequence = self.last_sequence;
        *self = replacement;
        Ok(())
    }

    fn cell(&self) -> u64 {
        (u64::from(self.config.sample_rate) + 5) / 10
    }

    pub fn push(&mut self, input: BoardInterval, pcm: &[f32]) -> BoardPush {
        if input.sequence <= self.last_sequence {
            return BoardPush::Stale;
        }
        self.last_sequence = input.sequence;
        let channels = self.config.layout.channel_count();
        let valid_shape = input.host.frames().is_some_and(|n| {
            n <= MAX_BLOCK_FRAMES as u64
                && n as usize * channels == pcm.len()
                && input.mapped_source.frames() == Some(n)
        });
        if !valid_shape
            || !input.identity.valid()
            || input.sample_rate != self.config.sample_rate
            || input.layout != self.config.layout
            || pcm.iter().any(|sample| !sample.is_finite())
        {
            self.reset();
            return BoardPush::Invalid;
        }
        if self.sealed
            && self
                .last
                .is_some_and(|last| last.identity == input.identity)
        {
            return BoardPush::Sealed;
        }
        let restart = self.last.is_some_and(|last| {
            last.identity != input.identity
                || last.sequence.checked_add(1) != Some(input.sequence)
                || last.host.end != input.host.start
                || last.mapped_source.end != input.mapped_source.start
        });
        if restart {
            self.reset();
        }
        let first = *self.first.get_or_insert(input);
        // No subtraction or origin + offset below should overflow across a valid run.
        if input.host.end.checked_sub(first.host.start).is_none()
            || input
                .mapped_source
                .end
                .checked_sub(first.mapped_source.start)
                .is_none()
        {
            self.reset();
            return BoardPush::Invalid;
        }
        let cell = self.cell();
        let origin = self.engine_origin;
        let exact_cells = &mut self.exact_cells;
        let latest = &mut self.latest;
        let stereo = &mut self.stereo;
        self.scratch.clear();
        self.scratch
            .extend(pcm.iter().map(|sample| f64::from(*sample)));
        self.engine.push_observed_with_session_facts_at(
            &self.scratch,
            MeterClockStart {
                position_samples: Some(input.host.start),
                epoch: Some(input.identity.clock.timeline_epoch),
                source: input.identity.clock.kind,
                ..MeterClockStart::unknown()
            },
            |frames, result, observed, _, _| {
                let Some(end) = frames
                    .checked_sub(origin)
                    .and_then(|n| i64::try_from(n).ok())
                    .and_then(|n| first.host.start.checked_add(n))
                else {
                    *latest = None;
                    *exact_cells = 0;
                    return;
                };
                let accepted = stereo.push_observation(observed);
                *exact_cells = if accepted && observed.len() / channels == cell as usize {
                    exact_cells.saturating_add(1).min(30)
                } else {
                    0
                };
                *latest = accepted.then(|| Observation {
                    end,
                    value: result.clone(),
                    stereo: stereo.snapshot(),
                });
            },
            |_| {},
        );
        self.spectrum.push(pcm, input);
        self.last = Some(input);
        if restart {
            BoardPush::Restarted
        } else {
            BoardPush::Accepted
        }
    }

    fn window(&self, metric: BoardMetric, end: i64, width: u64) -> Option<BoardWindow> {
        let (first, last) = (self.first?, self.last?);
        let start = end.checked_sub(i64::try_from(width).ok()?)?;
        if width == 0 || start < first.host.start || end > last.host.end {
            return None;
        }
        let mapped = |t: i64| {
            first
                .mapped_source
                .start
                .checked_add(t.checked_sub(first.host.start)?)
        };
        Some(BoardWindow {
            identity: last.identity,
            host: SampleRange { start, end },
            mapped_source: SampleRange {
                start: mapped(start)?,
                end: mapped(end)?,
            },
            sample_rate: self.config.sample_rate,
            layout: self.config.layout,
            metric,
            filter_origin_host: first.host.start,
        })
    }

    /// Cue completeness is provided independently by the selection owner, never inferred from Stop.
    pub fn seal_cue(
        &mut self,
        identity: BoardIdentity,
        host: SampleRange,
        source: SampleRange,
    ) -> bool {
        let (Some(first), Some(last), Some(frames)) = (self.first, self.last, host.frames()) else {
            return false;
        };
        if self.sealed
            || identity != last.identity
            || (host.start, host.end) != (first.host.start, last.host.end)
            || (source.start, source.end) != (first.mapped_source.start, last.mapped_source.end)
            || source.frames() != Some(frames)
            || self
                .engine
                .session_processed_frames()
                .checked_sub(self.processed_origin)
                != Some(frames)
        {
            return false;
        }
        let Some(window) = self.window(BoardMetric::LufsI, host.end, frames) else {
            return false;
        };
        self.integrated = self
            .engine
            .cached_session_summary()
            .lufs_i
            .map(|value| BoardFact { window, value });
        self.sealed = true;
        true
    }

    pub fn read(&self) -> Option<ReferenceBoardReceipt> {
        let (first, last) = (self.first?, self.last?);
        let cell = self.cell();
        let numeric = |metric, width, value: Option<f64>| {
            let latest = self.latest.as_ref()?;
            let window = self.window(metric, latest.end, cell * u64::from(width))?;
            let value = value.filter(|v| v.is_finite())?;
            (self.exact_cells >= width).then_some(BoardFact { window, value })
        };
        let vu = self.latest.as_ref().and_then(|latest| {
            let window = self.window(BoardMetric::Vu, latest.end, cell * 3)?;
            let value = [latest.stereo.vu_dbfs[0], latest.stereo.vu_dbfs[1]]
                .map(|v| v.filter(|v| v.is_finite()));
            (self.exact_cells >= 3 && value.iter().any(Option::is_some))
                .then_some(BoardFact { window, value })
        });
        let frequency = self.spectrum.latest_at(last.host.end).and_then(|frame| {
            let window = self.window(
                BoardMetric::Freq(self.config.spectrum_scope, self.config.spectrum_mode),
                frame.presentation_end_samples,
                u64::from(frame.aperture_samples),
            )?;
            (frame.has_valid_layout()
                && frame.windowed_energy > 0.0
                && frame.generation == last.identity.generation)
                .then(|| BoardFact {
                    window,
                    value: frame.clone(),
                })
        });
        let value = self.latest.as_ref().map(|latest| &latest.value);
        Some(ReferenceBoardReceipt {
            identity: last.identity,
            sequence: last.sequence,
            warmup: BoardWarmup {
                observed_frames: SampleRange {
                    start: first.host.start,
                    end: last.host.end,
                }
                .frames()?,
                exact_100ms_cells: self.exact_cells,
                has_full_spectral_aperture: self.spectrum.has_full_aperture(),
                cue_sealed_at_exact_end: self.sealed,
            },
            vu,
            lufs_s: numeric(BoardMetric::LufsS, 30, value.and_then(|r| r.lufs_s)),
            true_peak: numeric(BoardMetric::TruePeak, 4, value.and_then(|r| r.true_peak)),
            psr: numeric(BoardMetric::Psr, 30, value.and_then(|r| r.psr)),
            crest: numeric(BoardMetric::Crest, 4, value.and_then(|r| r.crest)),
            frequency,
            lufs_i: self.integrated.clone(),
            space: self.space(cell),
        })
    }

    fn space(&self, cell: u64) -> Option<BoardFact<BoardSpace>> {
        let latest = self.latest.as_ref()?;
        let stereo = &latest.stereo;
        if stereo.channels != 2 || self.exact_cells < 30 || stereo.field_observation_count != 30 {
            return None;
        }
        let window = self.window(BoardMetric::Space, latest.end, cell * 30)?;
        let mono_sum = self
            .window(BoardMetric::MonoSum, latest.end, cell)
            .and_then(|window| {
                stereo
                    .mono_sum_db
                    .iter()
                    .any(Option::is_some)
                    .then_some(BoardFact {
                        window,
                        value: stereo.mono_sum_db,
                    })
            });
        let mono_sum_approximate_below_hz = mono_sum.as_ref().and_then(|_| {
            let hz = stereo.mono_sum_approximate_below_hz;
            (hz.is_finite() && hz > 0.0).then_some(hz)
        });
        let density = stereo
            .field_density
            .iter()
            .any(|&n| n != 0)
            .then_some(stereo.field_density);
        let correlation = stereo.correlation.filter(|v| v.is_finite());
        let balance_db = stereo.balance_db.filter(|v| v.is_finite());
        if mono_sum.is_none()
            && density.is_none()
            && correlation.is_none()
            && balance_db.is_none()
            && stereo.balance_state == BalanceState::Unavailable
        {
            return None;
        }
        Some(BoardFact {
            window,
            value: BoardSpace {
                correlation,
                balance_db,
                balance_state: stereo.balance_state,
                density,
                mono_sum,
                mono_sum_approximate_below_hz,
            },
        })
    }
}

#[cfg(test)]
#[path = "reference_board_chain_tests.rs"]
mod tests;
