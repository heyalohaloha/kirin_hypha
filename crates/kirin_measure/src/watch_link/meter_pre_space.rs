//! PRE SPACE is owned by the PRE writer; never sourced from POST MIX.
use super::MAX_WATCH_BYTES;
use crate::{
    channel_layout::ChannelRole,
    meter_session::{MeterSessionPublication, WatchObservation, METER_STALL_AFTER},
    stereo_meter::BalanceState,
};
use serde::Serialize;
use std::time::Instant;

#[derive(Serialize)]
struct PreSpace {
    balance_db: Option<f64>,
    correlation: Option<f64>,
    balance_state: &'static str,
}
#[derive(Serialize)]
struct Wire {
    version: u8,
    pre: PreSpace,
    channels: u8,
    sample_rate_hz: u32,
    measurement_epoch: u64,
    generation: u64,
    observed_frames: u64,
    sampled_at_ms: u64,
    aperture_observations: Option<u8>,
}

pub(super) fn append(
    wire: &mut String,
    source: &MeterSessionPublication,
    observation: WatchObservation,
    sampled_at_ms: u64,
    now: Instant,
) {
    if !now
        .checked_duration_since(observation.measured_at)
        .is_some_and(|age| age < METER_STALL_AFTER)
        || observation.frames == 0
        || observation.frames > 9_007_199_254_740_991
    {
        return;
    }
    let Some(Some(snapshot)) = source.try_watch_mix_snapshot(observation, true) else {
        return;
    };
    if !(8000..=384_000).contains(&snapshot.sample_rate)
        || !matches!(snapshot.layout.channel_count(), 1 | 2)
        || (snapshot.layout.channel_count() == 2
            && (snapshot.layout.index_of(ChannelRole::Left).is_none()
                || snapshot.layout.index_of(ChannelRole::Right).is_none()))
    {
        return;
    }
    let round = |value: f64| {
        let value = (value * 100.0).round() / 100.0;
        if value == 0.0 {
            0.0
        } else {
            value
        }
    };
    let stereo = &snapshot.stereo;
    // The retained StereoMeter window can outlive a seek. It is current PRE
    // SPACE only once this continuous run spans all 30 observations.
    let window_current =
        snapshot.continuous_observed_frames >= u64::from((snapshot.sample_rate + 5) / 10) * 30;
    let state = if window_current {
        stereo.balance_state
    } else {
        BalanceState::Unavailable
    };
    let balance_db = match state {
        BalanceState::Numeric => stereo
            .balance_db
            .filter(|value| (-400.0..=400.0).contains(value))
            .map(round),
        _ => None,
    };
    let correlation = stereo
        .correlation
        .filter(|value| window_current && (-1.0..=1.0).contains(value))
        .map(round);
    let balance_state = match state {
        BalanceState::Numeric if balance_db.is_some() => "numeric",
        BalanceState::LeftOnly => "left_only",
        BalanceState::RightOnly => "right_only",
        _ => "unavailable",
    };
    let row = Wire {
        version: 1,
        pre: PreSpace {
            balance_db,
            correlation,
            balance_state,
        },
        channels: snapshot.layout.channel_count() as u8,
        sample_rate_hz: snapshot.sample_rate,
        measurement_epoch: observation.measurement_epoch,
        generation: observation.generation,
        observed_frames: observation.frames,
        sampled_at_ms,
        aperture_observations: (balance_state != "unavailable" || correlation.is_some())
            .then_some(30),
    };
    const KEY: &str = ",\"meter_pre_space\":";
    if let Ok(json) = serde_json::to_string(&row) {
        if json.len() <= 768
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
