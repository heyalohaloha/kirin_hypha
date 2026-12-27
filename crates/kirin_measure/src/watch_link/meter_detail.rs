//! Additional live LEVEL facts from one admitted meter snapshot and the selected editor controls.
use super::{Metadata, WatchMetadata, WatchView, MAX_WATCH_BYTES};
use crate::{
    channel_layout::ChannelRole,
    meter_session::{MeterSessionPublication, WatchObservation, METER_STALL_AFTER},
};
use serde::Serialize;
use std::{
    sync::Arc,
    time::{Duration, Instant},
};

#[derive(Clone, Copy)]
pub struct MeterDetailPrefs {
    pub epoch: u64,
    pub generation: u64,
    pub observed: u64,
    pub context: u8,
    pub scale: u8,
    pub vu_zero: i8,
    pub maximum: bool,
    pub coverage_pending: bool,
}
pub(super) struct StampedPrefs {
    at: Instant,
    value: MeterDetailPrefs,
}
#[derive(Serialize)]
struct Drum {
    context: &'static str,
    drum_crest_db: Option<f64>,
    track_crest_db: Option<f64>,
}
#[derive(Serialize)]
struct TpChannels {
    tp_l_dbtp: Option<f64>,
    tp_r_dbtp: Option<f64>,
    aperture_samples: Option<u32>,
}
#[derive(Serialize)]
struct Scale {
    mode: &'static str,
    min_lufs: f64,
    max_lufs: f64,
    min_delta_lu: f64,
    max_delta_lu: f64,
}
#[derive(Serialize)]
struct Wire {
    version: u8,
    meter_epoch: u64,
    generation: u64,
    observed_frames: u64,
    sampled_at_ms: u64,
    sample_rate_hz: u32,
    channels: u8,
    drum: Drum,
    max_lufs_s: Option<f64>,
    run_epoch: Option<u64>,
    session_max_lufs_s: Option<f64>,
    mode: &'static str,
    tp_channels: TpChannels,
    max_true_peak_state: &'static str,
    max_true_peak_dbtp: Option<f64>,
    max_true_peak_lower_bound_dbtp: Option<f64>,
    plr_state: &'static str,
    plr_db: Option<f64>,
    scale_mode: Scale,
    vu_zero_dbfs: i8,
}
impl WatchMetadata {
    pub fn observe_meter_detail_prefs(&self, input: Option<MeterDetailPrefs>) {
        let Ok(mut row) = self.inner.lock() else {
            return;
        };
        let allowed = row.opened.is_some()
            && !row.blind
            && !self.blind_barrier.load(super::Ordering::Acquire)
            && row.view.is_some_and(WatchView::has_meter_detail);
        let data = input
            .filter(|p| {
                allowed
                    && matches!(p.context, 1 | 2)
                    && p.scale <= 1
                    && matches!(p.vu_zero, -10 | -12 | -14 | -16 | -18 | -20)
                    && p.epoch != 0
                    && p.generation != 0
                    && p.observed != 0
            })
            .map(|value| {
                Arc::new(StampedPrefs {
                    at: Instant::now(),
                    value,
                })
            });
        if data.is_some() || row.meter_detail_prefs.is_some() {
            Arc::make_mut(&mut row).meter_detail_prefs = data;
        }
    }
}
pub(super) fn append(
    wire: &mut String,
    row: &Metadata,
    source: &MeterSessionPublication,
    observation: WatchObservation,
    sampled_at_ms: u64,
    now: Instant,
) {
    let Some(prefs) = row.meter_detail_prefs.as_ref().filter(|p| {
        now.checked_duration_since(p.at)
            .is_some_and(|age| age < Duration::from_millis(700))
            && now
                .checked_duration_since(observation.measured_at)
                .is_some_and(|age| age < METER_STALL_AFTER)
    }) else {
        return;
    };
    let p = prefs.value;
    if (p.epoch, p.generation, p.observed)
        != (
            observation.measurement_epoch,
            observation.generation,
            observation.frames,
        )
    {
        return;
    }
    let Some(Some(snapshot)) = source.try_watch_mix_snapshot(observation, true) else {
        return;
    };
    let channels = snapshot.layout.channel_count();
    if !(8000..=384_000).contains(&snapshot.sample_rate) || !matches!(channels, 1 | 2) {
        return;
    }
    let number = |v: Option<f64>| {
        v.filter(|x| (-400.0..=400.0).contains(x)).map(|x| {
            let n = (x * 100.0).round() / 100.0;
            if n == 0.0 {
                0.0
            } else {
                n
            }
        })
    };
    // B08 describes the left/right measuring aperture, not a mono Centre window.
    let has_lr_role = snapshot.layout.index_of(ChannelRole::Left).is_some()
        || snapshot.layout.index_of(ChannelRole::Right).is_some();
    let tp_window = has_lr_role
        && snapshot.stereo.true_peak_full_400ms
        && snapshot.continuous_observed_frames >= u64::from(snapshot.sample_rate / 10 * 4);
    let tp = |role| {
        tp_window
            .then(|| {
                snapshot
                    .layout
                    .index_of(role)
                    .and_then(|i| number(snapshot.stereo.true_peak_dbtp[i]))
            })
            .flatten()
    };
    let tp_max = number(snapshot.summary.max_true_peak);
    let tp_lower = snapshot
        .summary
        .max_true_peak
        .filter(|x| (-400.0..=400.0).contains(x))
        .map(|x| {
            // Rounding an unfinished maximum up would overstate the proven bound.
            let hundredths = (x * 100.0).floor();
            let rounded = hundredths / 100.0;
            let bound = if rounded > x {
                (hundredths - 1.0) / 100.0
            } else {
                rounded
            };
            if bound == 0.0 {
                0.0
            } else {
                bound
            }
        });
    let plr = number(snapshot.plr);
    let track = p.context == 1;
    let low = if p.scale == 0 { -60.0 } else { -36.0 };
    let data = Wire {
        version: 1,
        meter_epoch: p.epoch,
        generation: p.generation,
        observed_frames: p.observed,
        sampled_at_ms,
        sample_rate_hz: snapshot.sample_rate,
        channels: channels as u8,
        drum: Drum {
            context: if track { "TRACK" } else { "2MIX" },
            drum_crest_db: None,
            track_crest_db: track
                .then(|| {
                    number(if p.maximum {
                        snapshot.maximum.crest
                    } else {
                        snapshot.current.crest
                    })
                })
                .flatten(),
        },
        max_lufs_s: number(snapshot.run_max_lufs_s.map(|(_, value)| value)),
        run_epoch: snapshot.run_max_lufs_s.map(|(id, _)| id),
        session_max_lufs_s: number(snapshot.maximum.lufs_s),
        mode: if p.maximum { "max" } else { "current" },
        tp_channels: TpChannels {
            tp_l_dbtp: tp(ChannelRole::Left),
            tp_r_dbtp: tp(ChannelRole::Right),
            aperture_samples: tp_window.then_some(snapshot.sample_rate / 10 * 4),
        },
        max_true_peak_state: if tp_max.is_none() {
            "unavailable"
        } else if p.coverage_pending {
            "lower_bound"
        } else {
            "ready"
        },
        max_true_peak_dbtp: (!p.coverage_pending).then_some(tp_max).flatten(),
        max_true_peak_lower_bound_dbtp: p.coverage_pending.then_some(tp_lower).flatten(),
        plr_state: if track {
            "unsupported"
        } else if p.coverage_pending {
            "pending"
        } else if plr.is_some() {
            "ready"
        } else {
            "insufficient"
        },
        plr_db: (!track && !p.coverage_pending).then_some(plr).flatten(),
        scale_mode: Scale {
            mode: if p.scale == 0 { "WIDE" } else { "FOCUS" },
            min_lufs: low,
            max_lufs: 0.0,
            min_delta_lu: -12.0,
            max_delta_lu: 12.0,
        },
        vu_zero_dbfs: p.vu_zero,
    };
    const KEY: &str = ",\"meter_detail\":";
    if let Ok(json) = serde_json::to_string(&data) {
        if json.len() <= 2048
            && wire.ends_with('}')
            && wire.len() + KEY.len() + json.len() <= MAX_WATCH_BYTES
        {
            wire.pop();
            wire.push_str(KEY);
            wire.push_str(&json);
            wire.push('}');
        }
    }
}

#[cfg(test)]
mod vu_calibration_contract_tests {
    use super::*;
    #[test]
    fn all_editor_vu_choices_are_admitted_and_no_other_value_is() {
        let header = include_str!("../../../../juce_shell/src/HyphaVuCalibration.h");
        let body = header
            .split_once("choices {")
            .unwrap()
            .1
            .split_once('}')
            .unwrap()
            .0;
        let editor: Vec<i8> = body.split(',').map(|v| v.trim().parse().unwrap()).collect();
        assert_eq!(editor.len(), 6);
        assert!(editor.contains(&-10));
        let meta = WatchMetadata::default();
        meta.set_window(Some(1), WatchView::from_codes(1, 2, 1, 0));
        for v in i8::MIN..=i8::MAX {
            meta.observe_meter_detail_prefs(Some(MeterDetailPrefs {
                epoch: 1,
                generation: 1,
                observed: 4800,
                context: 1,
                scale: 0,
                vu_zero: v,
                maximum: false,
                coverage_pending: false,
            }));
            let admitted = meta
                .inner
                .lock()
                .unwrap()
                .meter_detail_prefs
                .as_ref()
                .map(|p| p.value.vu_zero);
            assert_eq!(admitted, editor.contains(&v).then_some(v), "choice {v}");
        }
    }
}
