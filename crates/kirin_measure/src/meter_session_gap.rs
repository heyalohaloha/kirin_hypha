//! Disconnected meter spans; explicit reset and gap preserve different facts.
use super::*;
impl MeterSession {
    /// A project/render position jump is not missing PCM. Preserve all absolute
    /// audio windows and FIR; only retire facts that bind a window to a position.
    pub(crate) fn cut_position_evidence(&mut self) {
        self.retire_w5();
        self.time.retire_current();
        self.run_max_lufs_s = None;
        if !self.content_windows.is_empty() {
            self.content_windows.clear();
            self.content_revision = self.content_revision.wrapping_add(1);
        }
        // MeterClockTracker and ContentGrid see the next position themselves.
        // Do not discard pending accepted samples or reset their clock queue.
    }

    /// Worker accepted-frame ledger: positions are irrelevant. Missing marker
    /// or forward/backward ordinal gap retires windows at the actual accepted boundary.
    /// An unavailable ordinal is not evidence of missing samples.
    pub(crate) fn note_capture_chunk(
        &mut self,
        start: Option<u64>,
        frames: u64,
        missing: bool,
    ) -> bool {
        let gap = self
            .next_capture_frame
            .zip(start)
            .is_some_and(|(a, b)| a != b);
        self.next_capture_frame = start.and_then(|at| at.checked_add(frames));
        if missing || gap {
            self.cut_missing_input();
        }
        missing || gap
    }

    /// Explicit missing producer samples, unlike a project-coordinate jump.
    pub(crate) fn cut_missing_input(&mut self) {
        self.cut_measurement_gap();
        self.current = MeasureResult::default();
    }

    pub(crate) fn cut_measurement_gap(&mut self) {
        let partial = self.engine.cut_meter_gap();
        self.unpublished_gap_frames = self.unpublished_gap_frames.saturating_add(partial);
        // engine はためた途中の音も捨てた。比べの帳簿の「まだ閉じていない数」も 0 へ戻す。
        // retire だけだと捨てた数を待ち続け、以後の窓の位置がずれて M と S が戻らない。
        self.w5_tail.clear();
        if let Some(w5) = self.w5.as_mut() {
            w5.reset();
        }
        self.time.retire_current();
        self.time.cut_heard();
        self.clock.discard_gap();
        self.stereo.cut_meter_gap();
        // 端の音も捨てたので、停止の時に足した回数は外す。
        self.extras.discard_unobserved();
        // 捨てる物がある時だけ版を進める（何も無いのに公開をやり直さない）。
        if !self.content_windows.is_empty() {
            self.content_windows.clear();
            self.content_revision = self.content_revision.wrapping_add(1);
        }
        self.run_max_lufs_s = None;
        // PSR は欠けた入力の直後から空にする（N1825）。SONG と MAX は残す。
        self.current.psr = None;
        self.summary = self.engine.cached_session_summary();
        self.maximum.true_peak = self.summary.max_true_peak;
        // The old current receipt remains stamped at its original position until
        // the first actual new observation. No invalid span adds frames or values.
    }

    /// 数でない音の塊。窓を切った上で current も空にする（前の値を今の値に見せない、N1762）。
    /// 次の正しい塊からは、窓が埋まった物から戻る。
    pub(crate) fn cut_nonfinite_span(&mut self) {
        self.cut_measurement_gap();
        self.current = MeasureResult::default();
    }

    pub fn reset(&mut self) {
        self.w5_tail.clear();
        if let Some(w5) = self.w5.as_mut() {
            w5.reset();
        }
        self.time.reset();
        self.engine.reset();
        self.processed_origin_frames = self.engine.session_processed_frames();
        self.generation = self.generation.wrapping_add(1).max(1);
        self.active_frames = 0;
        self.next_capture_frame = None;
        self.state = MeterSessionState::Empty;
        self.current = MeasureResult::default();
        self.maximum = MeasureResult::default();
        self.max_lufs_m = None;
        self.run_max_lufs_s = None;
        self.song_psr_at_max_s = None;
        self.summary = SessionSummary::default();
        self.stopped_max_tp = None;
        self.extras = Default::default();
        self.stopped_ebu_cutoff = None;
        self.observed_frames = 0;
        self.unpublished_gap_frames = 0;
        self.stereo.reset();
        self.clock.reset();
        self.content_windows.clear();
        self.content_revision = self.content_revision.wrapping_add(1);
        self.history.reset();
        self.held_clips = Default::default(); // run の番号は 1 から数え直す。
        self.history_revision = self.history_revision.wrapping_add(1);
    }
}
