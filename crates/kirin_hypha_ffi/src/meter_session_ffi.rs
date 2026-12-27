use kirin_measure::channel_layout::MAX_ABI_CHANNELS;
use kirin_measure::{BalanceState, MeterSessionSnapshot, MeterSessionState};
use std::panic::{catch_unwind, AssertUnwindSafe};

use super::channel_abi::{channel_positions, widen};
use super::{
    opt_f64, KirinHyphaEngine, KirinMeterRunExtra, KirinMeterSession, KIRIN_BALANCE_LEFT_ONLY,
    KIRIN_BALANCE_NUMERIC, KIRIN_BALANCE_RIGHT_ONLY, KIRIN_BALANCE_UNAVAILABLE,
    KIRIN_METER_SESSION_ACTIVE, KIRIN_METER_SESSION_EMPTY, KIRIN_METER_SESSION_PAUSED,
    KIRIN_MONO_SUM_BAND_COUNT, KIRIN_STEREO_FIELD_SIZE,
};

impl KirinHyphaEngine {
    /// Clears only the user-resettable Hybrid VU TP maximum and Clip latch.
    pub fn clear_meter_peak_clip_holds(&self) -> bool {
        let Some(session) = self.meter_session.as_ref() else {
            return false;
        };
        let Ok(mut session) = session.lock() else {
            return false;
        };
        session.clear_peak_clip_holds();
        if let Some(publication) = self.meter_session_publication.as_ref() {
            publication.publish(session.snapshot());
        }
        true
    }

    /// Only an explicit user action may discard the always-on meter session.
    /// Serializing with the Measure worker avoids losing an in-flight observation.
    pub fn reset_meter_session(&self) -> bool {
        let Some(session) = self.meter_session.as_ref() else {
            return false;
        };
        let Ok(mut session) = session.lock() else {
            return false;
        };
        let Ok(mut watch_max) = self.watch_max.lock() else {
            return false;
        };
        let Ok(published) = self.measure_result.lock() else {
            return false;
        };
        self.record_sm.reset_meter_session(&mut session);
        watch_max.reset_excluding(&published);
        drop(published);
        if let Some(publication) = self.meter_session_publication.as_ref() {
            publication.publish(session.snapshot());
        }
        if let Some(exchange) = self.meter_delta_history.as_ref() {
            exchange.reset();
        }
        true
    }
}

/// Clears only the Hybrid VU TP maximum and Clip latch after an explicit user action.
///
/// # Safety
/// `handle` must either be null or point to a live engine. Call from the UI/control thread.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_clear_meter_peak_clip_holds(
    handle: *mut KirinHyphaEngine,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        !handle.is_null() && unsafe { (&*handle).clear_meter_peak_clip_holds() }
    }))
    .unwrap_or(false)
}

/// Discards the always-on meter session after an explicit user action.
///
/// # Safety
/// `handle` must either be null or point to a live engine. Call from the UI/control thread.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_reset_meter_session(handle: *mut KirinHyphaEngine) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        !handle.is_null() && unsafe { (&*handle).reset_meter_session() }
    }))
    .unwrap_or(false)
}

pub(super) fn to_c_meter_session(snapshot: &MeterSessionSnapshot) -> KirinMeterSession {
    let state = match snapshot.state {
        MeterSessionState::Empty => KIRIN_METER_SESSION_EMPTY,
        MeterSessionState::Active => KIRIN_METER_SESSION_ACTIVE,
        MeterSessionState::Paused => KIRIN_METER_SESSION_PAUSED,
    };
    let balance_state = match snapshot.stereo.balance_state {
        BalanceState::Unavailable => KIRIN_BALANCE_UNAVAILABLE,
        BalanceState::Numeric => KIRIN_BALANCE_NUMERIC,
        BalanceState::LeftOnly => KIRIN_BALANCE_LEFT_ONLY,
        BalanceState::RightOnly => KIRIN_BALANCE_RIGHT_ONLY,
    };
    let measured = (snapshot.stereo.channels as usize).min(MAX_ABI_CHANNELS);
    KirinMeterSession {
        generation: snapshot.generation,
        active_frames: snapshot.active_frames,
        observed_frames: snapshot.observed_frames,
        sample_rate: snapshot.sample_rate,
        state,
        // [0]: a complete observation exists in the current playback run (cleared by pause/resume).
        reserved: [u8::from(snapshot.continuous_observed_frames > 0), 0, 0],
        lufs_m: opt_f64(snapshot.current.lufs_m),
        lufs_s: opt_f64(snapshot.current.lufs_s),
        lufs_i: opt_f64(snapshot.summary.lufs_i),
        lra: opt_f64(
            snapshot
                .summary
                .lra
                .filter(|_| snapshot.active_seconds() >= 60.0),
        ),
        true_peak: opt_f64(snapshot.current.true_peak),
        max_true_peak: opt_f64(snapshot.summary.max_true_peak),
        plr: opt_f64(snapshot.plr),
        channels: snapshot.stereo.channels,
        balance_state,
        // 測定しているのは `channels` 本だけ。残りのスロットは「測っていない」で埋める。
        channel_clip_latched: widen(&snapshot.stereo.clip_latched.map(u8::from)[..measured], 0),
        stereo_reserved: [0; 6],
        sample_peak_dbfs: widen(
            &snapshot.stereo.sample_peak_dbfs.map(opt_f64)[..measured],
            f64::NAN,
        ),
        sample_peak_hold_dbfs: widen(
            &snapshot.stereo.sample_peak_hold_dbfs.map(opt_f64)[..measured],
            f64::NAN,
        ),
        channel_true_peak_dbtp: widen(
            &snapshot.stereo.true_peak_dbtp.map(opt_f64)[..measured],
            f64::NAN,
        ),
        channel_max_true_peak_dbtp: widen(
            &snapshot.stereo.max_true_peak_dbtp.map(opt_f64)[..measured],
            f64::NAN,
        ),
        clip_events: widen(&snapshot.stereo.clip_events[..measured], 0),
        balance_db: opt_f64(snapshot.stereo.balance_db),
        correlation: opt_f64(snapshot.stereo.correlation),
        field_size: if snapshot.stereo.channels == 2 {
            KIRIN_STEREO_FIELD_SIZE
        } else {
            0
        },
        field_observation_count: snapshot.stereo.field_observation_count,
        field_reserved: [0; 6],
        field_density: snapshot.stereo.field_density,
        max_lufs_m: opt_f64(snapshot.max_lufs_m),
        channel_vu_dbfs: widen(&snapshot.stereo.vu_dbfs.map(opt_f64)[..measured], f64::NAN),
        channel_instant_true_peak_dbtp: widen(
            &snapshot.stereo.instant_true_peak_dbtp.map(opt_f64)[..measured],
            f64::NAN,
        ),
        mono_sum_band_count: if snapshot.stereo.mono_sum_db.iter().any(Option::is_some) {
            KIRIN_MONO_SUM_BAND_COUNT as u8
        } else {
            0
        },
        mono_sum_reserved: [0; 3],
        mono_sum_approximate_below_hz: snapshot.stereo.mono_sum_approximate_below_hz,
        mono_sum_db: snapshot
            .stereo
            .mono_sum_db
            .map(|value| value.unwrap_or(f32::NAN)),
        channel_positions: channel_positions(snapshot.layout),
        layout_id: snapshot.layout.id().to_abi(),
        layout_reserved: [0; 7],
        measurement_epoch: snapshot.measurement_epoch,
        song_psr: opt_f64(snapshot.song_psr),
        tail_clip_events: widen(&snapshot.stop_tail.level_clip_events[..measured], 0),
        run_extras: snapshot.stop_tail.runs.map(|extra| KirinMeterRunExtra {
            run_id: extra.run_id,
            true_peak_dbtp: opt_f64(extra.true_peak_dbtp),
            clip_events: widen(&extra.clip_events, 0),
        }),
    }
}
