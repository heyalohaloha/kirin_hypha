//! RUN の点の合計に入らない分を、履歴の点・保存・CSV を変えずに再生ごとに持つ（表示用の足し分）。
//! 入らないのは 2 つ：停止の前の端（100 ms に満たない受け取り済みの音）と、再生が変わって次の点が
//! 無くなった持ち越し分。どちらも LEVEL は数えるので、足せば LEVEL の合計と RUN の合計が同じになる。
use super::*;
use crate::channel_layout::MAX_ABI_CHANNELS;

/// RUN の画面が一度に見せる再生の数。足りない時は古い方から捨て、その再生は点の数のまま。
pub const METER_RUN_EXTRA_CAPACITY: usize = 6;

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct RunExtra {
    /// TIME の履歴の `run_id`。0 は空き。
    pub run_id: u64,
    pub clip_events: [u32; METER_HISTORY_CHANNELS],
    /// 停止の前の端の True Peak（dBTP）。RUN の最大と比べる。
    pub true_peak_dbtp: Option<f64>,
}

/// 古い順。空きは後ろ。
pub type RunExtras = [RunExtra; METER_RUN_EXTRA_CAPACITY];

/// 画面へ渡す足し分。
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct StopTail {
    /// LEVEL の CLIP に足す分（停止の前の端で、まだ観測していない回数）。
    pub level_clip_events: [u64; MAX_ABI_CHANNELS],
    /// RUN の行に足す分。
    pub runs: RunExtras,
}

fn add(table: &mut RunExtras, run_id: u64, clips: [u32; METER_HISTORY_CHANNELS], tp: Option<f64>) {
    if clips == [0; METER_HISTORY_CHANNELS] && tp.is_none() {
        return;
    }
    let found = table
        .iter()
        .position(|e| e.run_id == run_id || e.run_id == 0);
    let index = found.unwrap_or_else(|| {
        table.rotate_left(1);
        table[METER_RUN_EXTRA_CAPACITY - 1] = RunExtra::default();
        METER_RUN_EXTRA_CAPACITY - 1
    });
    let entry = &mut table[index];
    entry.run_id = run_id;
    for (held, count) in entry.clip_events.iter_mut().zip(clips) {
        *held = held.saturating_add(count);
    }
    entry.true_peak_dbtp = match (entry.true_peak_dbtp, tp) {
        (Some(old), Some(new)) => Some(old.max(new)),
        (old, new) => new.or(old),
    };
}

fn history_channels(counts: [u64; MAX_ABI_CHANNELS]) -> [u32; METER_HISTORY_CHANNELS] {
    std::array::from_fn(|channel| counts[channel].min(u64::from(u32::MAX)) as u32)
}

#[derive(Debug, Default)]
pub(super) struct Extras {
    table: RunExtras,
    /// 停止の時に表へ入れた端のうち、まだ観測していない回数とその再生。観測した時に二重に数えない。
    unobserved: [u64; MAX_ABI_CHANNELS],
    unobserved_run: Option<u64>,
}

impl Extras {
    /// 区切り 1 つの回数を精算し、点に入れる回数を返す。停止の時に表へ入れた分は引き、再生が変わって
    /// 点の無くなる持ち越し分は表へ移す。`newest` は今受けている再生。
    pub(super) fn settle(
        &mut self,
        held: &mut clip_carry::HeldClips,
        observed: bool,
        newest: Option<u64>,
        clock: &crate::meter_clock::MeterObservationClock,
        mut counts: [u32; METER_HISTORY_CHANNELS],
    ) -> [u32; METER_HISTORY_CHANNELS] {
        let mut run_id = clock.run_id;
        if observed && self.unobserved_run.take().is_some() {
            let tail = history_channels(std::mem::take(&mut self.unobserved));
            for (count, tail) in counts.iter_mut().zip(tail) {
                *count = count.saturating_sub(tail);
            }
            // 端と次の再生が 1 つの区切りに入った時、残りは次の再生の分。
            if !clock.usable_for_history {
                run_id = newest.unwrap_or(run_id);
            }
        }
        if let Some((left, clips)) = held.leave(run_id) {
            add(&mut self.table, left, clips, None);
        }
        held.settle(run_id, clock.usable_for_history, counts)
    }

    /// 欠けた入力で端の音を捨てた：LEVEL が数えないので、表からも外す。
    pub(super) fn discard_unobserved(&mut self) {
        let tail = history_channels(std::mem::take(&mut self.unobserved));
        if let Some(run_id) = self.unobserved_run.take() {
            for entry in self.table.iter_mut().filter(|e| e.run_id == run_id) {
                for (held, count) in entry.clip_events.iter_mut().zip(tail) {
                    *held = held.saturating_sub(count);
                }
            }
        }
    }
}

impl MeterSession {
    /// 停止の直前の再生の端を表へ入れる。測定の状態は変えない。
    pub(super) fn keep_stop_tail(&mut self) {
        let Some(run_id) = self.clock.current_input_run() else {
            return;
        };
        let all = self.stereo.peek_clip_events(self.engine.unpublished_pcm());
        let mut clips = history_channels(std::array::from_fn(|channel| {
            all[channel].saturating_sub(self.extras.unobserved[channel])
        }));
        if let Some((_, held)) = self.held_clips.take(run_id) {
            for (count, held) in clips.iter_mut().zip(held) {
                *count = count.saturating_add(held);
            }
        }
        // 前の停止の端がまだ観測前なら、その True Peak はこの再生の物とは分けられない。
        let tp = if self.extras.unobserved_run.is_none() {
            self.engine.unpublished_true_peak_dbtp()
        } else {
            None
        };
        add(&mut self.extras.table, run_id, clips, tp);
        self.extras.unobserved = all;
        self.extras.unobserved_run = Some(run_id);
    }

    pub(super) fn stop_tail(&self) -> StopTail {
        let mut runs = self.extras.table;
        if let Some((run_id, held)) = self.held_clips.pending() {
            add(&mut runs, run_id, held, None);
        }
        StopTail {
            level_clip_events: self.extras.unobserved,
            runs,
        }
    }
}
