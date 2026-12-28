//! リアルタイム計測エンジン。
//!
//! Measure Thread が呼び出す。Audio Thread のリングバッファから受け取った
//! インターリーブ f64 サンプルを ebur128 と独自スライディングウィンドウで処理する。
//! EBU Tech 3341の20ms alignment testを取りこぼさないよう内部解析は10ms、既存の
//! MeasureResult / TRACE / GUI observer公開は100msのまま分離する。

#[path = "reference_metrics.rs"]
pub mod reference_metrics;

use ebur128::{EbuR128, Mode};
use std::collections::VecDeque;

use crate::channel_layout::ChannelLayout;
use crate::{MeasureResult, MeterClockStart};

#[path = "content_grid.rs"]
mod content_grid;
use crate::meter_clock::MeterClockTracker;
use content_grid::ContentGrid;
#[path = "engine_input.rs"]
mod input;
#[path = "psr_window.rs"]
mod psr_window;
pub(crate) use content_grid::ContentWindowObservation;

/// B-205: サブサイレンス・フロア。実プログラム素材（おおむね -60..0 LUFS / dBTP）の遥か下に置く。
/// 無音ゲート（-140 dBFS / Audio Thread）を僅かに越える微小残渣（dither / denormal / fade tail）が
/// momentary loudness / true peak を巨大負値（例: -180 LUFS）として描画するのを防ぐ。フロア未満は
/// 「無信号」とみなし `None`（GUI `---`）にする。Measure Thread 単一点での floor なので JSON / IO /
/// 両 GUI が一斉に `---` へ収束する（B-205 信号状態修正の defense-in-depth）。
const LUFS_VALID_FLOOR_LUFS: f64 = -100.0;
const TP_VALID_FLOOR_DBTP: f64 = -100.0;

/// Record セッション終了時の集計値（B-043）。
///
/// `MeasureEngine::finalize()` が `EbuR128` から抽出して返す。
/// 3層隔離維持のため IO Thread（`PluginDataWriter`）は `EbuR128` を直接持たない。
/// Measure Thread が finalize() を呼び、`Arc<Mutex<Option<SessionSummary>>>` 経由で
/// IO Thread に渡し、IO Thread が `PluginDataWriter::set_session_aggregates()` で
/// JSON に注入する。
#[derive(Debug, Clone, Copy, Default)]
pub struct SessionSummary {
    /// EBU R128 Integrated Loudness [LUFS]。`loudness_global()` の結果。
    pub lufs_i: Option<f64>,
    /// EBU R128 Loudness Range [LU]。`loudness_range()` の結果。
    pub lra: Option<f64>,
    /// セッション内 True Peak 全チャンネル最大値 [dBTP] = tp_session_max（正本）。
    /// `ebu.true_peak(ch)` は init（reset）以降の inter-sample running max（linear）。
    /// 20·log10 で dBTP 化済。`compute()` が返す `MeasureResult.tp_session_max` と同一定義。
    pub max_true_peak: Option<f64>,
    /// この集計を出したエンジンのレイアウト。Record がどの配置を測ったかを、engine から
    /// 書き手まで運ぶ唯一の経路である。`None` は旧経路（レイアウトを持たない構築）。
    pub layout: Option<ChannelLayout>,
}

/// True Peak「直近」窓の幅（フレーム）。LUFS-M と同じ 400ms（B-074）。
///
/// B-074 以前は wall-clock 2 秒窓（`Instant` 比較）だったが、(1) コメントが主張する
/// 400ms と実値 2s が乖離していた、(2) wall-clock は offline/高速 bounce で
/// 音声時間と測定窓がズレた。本定数はサンプル（フレーム）基準で、accum 投入済み
/// フレーム数を基準に失効させる。スレッドスケジューリング揺らぎで push() が遅れても、
/// 窓は処理済みフレームで進むため（壁時計でない）TP が一瞬 --- に落ちない。
/// transport 停止時は SignalState=Inactive が即座に --- を宣言し、再開時は
/// `reset()` が tp_window をクリアするため、停止前ピークの持ち越しは起きない。
/// Hypha only publishes interpolated True Peak at rates supported by its scanner.
pub enum RateMetric {
    TruePeak,
    Loudness,
    Psr,
    Carrier(u32),
}
pub fn metric_rate_supported(rate: u32, metric: RateMetric) -> bool {
    let tp = (8_000..=192_000).contains(&rate);
    let loudness = rate >= 8_000 && rate.is_multiple_of(10);
    match metric {
        RateMetric::TruePeak => tp,
        RateMetric::Loudness => loudness,
        RateMetric::Psr => tp && loudness,
        RateMetric::Carrier(hz) => u64::from(rate) > 2 * u64::from(hz),
    }
}
pub(crate) fn true_peak_rate_supported(rate: u32) -> bool {
    metric_rate_supported(rate, RateMetric::TruePeak)
}

fn tp_recent_window_frames(sample_rate: u32) -> u64 {
    // ebur128 と100ms境界を共有する。丸めも100msを4倍し、400ms窓にする。
    ((sample_rate as u64 + 5) / 10) * 4
}

/// ebur128と同じ100msフレーム数を10個の解析区間へ分配する。
///
/// 標準sample rateでは各10msは同数フレームになる。例えば44,105Hzのように
/// 100で割り切れない場合は、10区間の合計が必ず丸め後の100msと一致するよう、
/// 441/442フレームの可変長区間に分ける。
fn analysis_chunk_frames(publish_frames: usize, phase: u8) -> usize {
    debug_assert!(phase < 10);
    let start = usize::from(phase) * publish_frames / 10;
    let end = (usize::from(phase) + 1) * publish_frames / 10;
    end - start
}

fn maximum(current: Option<f64>, candidate: Option<f64>) -> Option<f64> {
    match (current, candidate) {
        (Some(current), Some(candidate)) => Some(current.max(candidate)),
        (current, candidate) => current.or(candidate),
    }
}

/// リアルタイム計測エンジン（Measure Thread 専用。Send 不要）。
pub struct MeasureEngine {
    ebu: EbuR128,
    n_channels: usize,

    /// 400ms スライディングウィンドウ（インターリーブ f64）。
    /// Crest Factor のサンプルピーク / RMS を計算する。PSR は別の 3 秒 TP 窓。
    window_400ms: VecDeque<f64>,
    /// 400ms ウィンドウの上限要素数（sample_rate × 0.4 × n_channels）
    window_400ms_cap: usize,

    /// ebur128 への投入をまとめる10ms解析バッファ（インターリーブ f64）。
    accum: Vec<f64>,
    /// 次の約10ms解析区間の要素数。10区間の合計は常に`publish_target`。
    analysis_target: usize,
    /// 100ms内の次の解析区間番号（0..=9）。
    analysis_phase: u8,

    /// B-078/B-605: ebur128投入用の再利用バッファ（事前確保）。10msチャンクごとの
    /// `drain().collect()` 新 Vec 確保を排し、`clear()` + `extend` で使い回す。
    /// Measure Thread上のalloc churnを除去する。
    chunk_buf: Vec<f64>,

    /// 既存observerへ渡す正本100ms PCM。内部10ms解析とUI/TRACE cadenceを分離する。
    publish_buf: Vec<f64>,
    /// ebur128と同じ丸め規則の100ms要素数。
    publish_target: usize,

    /// EBU Tech 3341 #10/#11/#13/#14用の、reset以降10ms cadence最大値。
    /// 現在値の100ms公開やSessionSummary ABIには混ぜない。
    max_lufs_m: Option<f64>,
    max_lufs_s: Option<f64>,

    /// observer公開済みの累積フレーム数（per-channel / 100ms境界）。既存TRACE clock契約。
    total_frames: u64,

    /// 10 ms analysis clock for TIME. Independent from exact EBU ingress at pause.
    analysis_frames: u64,
    /// Successful EBU submissions (per-channel). Continues across session reset;
    /// the caller rebases coverage at reset. Never inferred from accepted PCM.
    ebu_frames: u64,
    // Presentation only: exact processed duration since this distribution's reset.
    lra_display_origin: u64,
    lra_display_minimum_frames: u64,
    /// Prefix of accum already submitted to EBU at a pause (interleaved samples).
    /// Retained only for the existing 10/100 ms cadence, not for EBU replay.
    ebu_precounted: usize,
    ebu_precounted_peak: f64,
    true_peak_prefix_valid: bool,

    /// True Peak「直近」窓（B-074: フレーム基準）。
    ///
    /// エントリ = (per-chunk inter-sample true_peak linear値, 記録時点の analysis_frames)。
    /// ebur128 の true_peak() は累積最大値（running max）で transport 停止後も古いピークが
    /// 残るため、prev_true_peak()（直近 add_frames チャンク内ピーク）を使い、フレーム基準で
    /// 直近 400ms 以内のエントリのみを最大化して tp_recent を得る（LUFS-M と同窓 / T-3）。
    tp_window: VecDeque<(f64, u64)>,
    /// tp_window の失効しきい値（フレーム / = 400ms）。
    tp_window_frames: u64,
    psr_window: psr_window::PsrWindow,

    /// このエンジンが作られたレイアウト。チャンネル数の出所であり、再生成判定の材料。
    layout: ChannelLayout,

    /// MeterSessionだけが有効化する、同じEBU投入を読む共通content格子。Watch/Recordには
    /// 追加のclock queueやqueryを持たせない。
    content_grid: Option<ContentGrid>,
    /// Only Meter Session aligns publication to the native DAW grid.
    publication_clock: Option<MeterClockTracker>,
    gap_ebu_origin: Option<u64>,
}

impl MeasureEngine {
    /// 新規計測エンジンを生成する。
    ///
    /// `layout` がチャンネル数と ebur128 の map の両方を決める。B-955 以降 map は常に明示で、
    /// ebur128 の default map（index 5 より後を `Unused` に固定）へは決して落ちない。
    ///
    /// # Errors
    /// ebur128 の初期化失敗時と map 適用失敗時に Err を返す。
    pub fn new(sample_rate: u32, layout: ChannelLayout) -> Result<Self, String> {
        let n_channels = layout.channel_count();
        // LUFS-M (Mode::M) + LUFS-S(PSR用, Mode::S) + Integrated (Mode::I)
        // + LRA (Mode::LRA) + True Peak (Mode::TRUE_PEAK)
        // B-043: Integrated / LRA は Record 終了時に finalize() で集計
        // （loudness_global / loudness_range）。Watch 中は読み出さない。
        let mode = Mode::M | Mode::S | Mode::I | Mode::LRA | Mode::TRUE_PEAK;
        let mut ebu = EbuR128::new(n_channels as u32, sample_rate, mode)
            .map_err(|e| format!("EbuR128::new: {:?}", e))?;
        // `reset()` は map を触らないので、ここで一度入れれば Record 跨ぎでも保たれる
        // （vendor/ebur128/src/ebur128.rs:555 実読）。
        ebu.set_channel_map(&layout.loudness_map())
            .map_err(|e| format!("set_channel_map: {e:?}"))?;
        ebu.enable_cached_window_queries();

        // ebur128が採用する丸め後の100msフレーム数を観測時刻の正本にする。
        let publish_frames = (sample_rate as usize + 5) / 10;
        if publish_frames < 10 {
            return Err(format!(
                "sample rate {sample_rate} Hz is too low for 10ms analysis cadence"
            ));
        }
        let publish_target = publish_frames * n_channels;
        let analysis_capacity = publish_frames.div_ceil(10) * n_channels;
        let analysis_target = analysis_chunk_frames(publish_frames, 0) * n_channels;

        // 400ms = 丸め後100ms × 4 × n_channels（インターリーブ要素数）
        let window_400ms_cap = publish_frames * 4 * n_channels;

        Ok(Self {
            ebu,
            n_channels,
            window_400ms: VecDeque::with_capacity(window_400ms_cap + 16),
            window_400ms_cap,
            accum: Vec::with_capacity(analysis_capacity * 2),
            analysis_target,
            analysis_phase: 0,
            chunk_buf: Vec::with_capacity(analysis_capacity),
            publish_buf: Vec::with_capacity(publish_target),
            publish_target,
            max_lufs_m: None,
            max_lufs_s: None,
            total_frames: 0,
            analysis_frames: 0,
            ebu_frames: 0,
            lra_display_origin: 0,
            lra_display_minimum_frames: u64::from(sample_rate) * 60,
            ebu_precounted: 0,
            ebu_precounted_peak: 0.0,
            true_peak_prefix_valid: true,
            // 最大40エントリ（400ms / 10ms）。フレーム基準で失効するので容量は余裕を持つ。
            tp_window: VecDeque::with_capacity(48),
            tp_window_frames: tp_recent_window_frames(sample_rate),
            psr_window: psr_window::PsrWindow::new(sample_rate),
            layout,
            content_grid: None,
            publication_clock: None,
            gap_ebu_origin: None,
        })
    }

    /// エンジン状態を完全リセットする。
    ///
    /// - ebur128 内部状態（FIR 補間フィルタ遅延ライン・LUFS 履歴・true_peak running max）をクリア
    /// - tp_window / window_400ms / accum をクリア
    ///
    /// SignalState が非Active → Active に遷移したとき Measure Thread が呼ぶ。
    /// 前のセッションの FIR フィルタ遅延ライン（12 タップ）が新セッション最初の
    /// TP に影響するのを防ぐ。`total_frames` は相対距離専用なので維持する。
    pub fn reset(&mut self) {
        self.ebu.reset();
        self.lra_display_origin = self.ebu_frames;
        self.gap_ebu_origin = None;
        self.true_peak_prefix_valid = true;
        if self.content_grid.is_none() {
            self.publication_clock = None;
        }
        self.tp_window.clear();
        self.psr_window.clear();
        self.window_400ms.clear();
        self.accum.clear();
        self.ebu_precounted = 0;
        self.ebu_precounted_peak = 0.0;
        self.analysis_phase = 0;
        self.analysis_target =
            analysis_chunk_frames(self.publish_target / self.n_channels, 0) * self.n_channels;
        self.publish_buf.clear();
        self.max_lufs_m = None;
        self.max_lufs_s = None;
        if let Some(clock) = self.publication_clock.as_mut() {
            clock.reset();
        }
        if let Some(grid) = self.content_grid.as_mut() {
            grid.reset();
        }
    }

    /// Worker-side cut after a rejected or disconnected input span. Complete old
    /// accepted EBU prefix exactly, but never publish a cross-gap TIME cell.
    pub(crate) fn cut_meter_gap(&mut self) -> u64 {
        let unpublished = self.pending_frames();
        let buffered = (self.accum.len() / self.n_channels) as u64;
        let unseen = ((self.accum.len() - self.ebu_precounted) / self.n_channels) as u64;
        if !self.settle_session_pause(unseen) {
            self.true_peak_prefix_valid = false;
        }
        self.ebu.cut_preserving_measurements();
        self.gap_ebu_origin = Some(self.ebu_frames);
        self.analysis_frames = self.analysis_frames.saturating_add(buffered);
        self.total_frames = self.total_frames.saturating_add(unpublished);
        self.tp_window.clear();
        // PSR の 3 秒の窓も切れ目をまたがない（N1825）。
        self.psr_window.clear();
        self.window_400ms.clear();
        self.accum.clear();
        self.publish_buf.clear();
        self.ebu_precounted = 0;
        self.ebu_precounted_peak = 0.;
        self.analysis_phase = 0;
        self.analysis_target =
            analysis_chunk_frames(self.publish_target / self.n_channels, 0) * self.n_channels;
        if let Some(clock) = self.publication_clock.as_mut() {
            clock.discard_gap();
        }
        if let Some(grid) = self.content_grid.as_mut() {
            grid.discard_gap();
        }
        unpublished
    }

    fn meter_gap_ready(&self, windows_100ms: u64) -> bool {
        self.gap_ebu_origin.is_none_or(|origin| {
            self.ebu_frames.saturating_sub(origin)
                >= windows_100ms * (self.publish_target / self.n_channels) as u64
        })
    }

    pub(crate) fn enable_content_grid(&mut self, sample_rate: u32) {
        self.content_grid = ContentGrid::new(sample_rate);
        self.publication_clock = Some(MeterClockTracker::new());
    }

    #[cfg(test)]
    pub(crate) fn break_psr_continuity(&mut self) {
        self.psr_window.clear();
    }

    pub(crate) fn break_content_continuity(&mut self) {
        self.psr_window.clear();
        if let Some(clock) = self.publication_clock.as_mut() {
            clock.break_continuity();
        }
        if let Some(grid) = self.content_grid.as_mut() {
            grid.break_continuity();
        }
    }

    /// このエンジンが作られたレイアウト。
    pub fn layout(&self) -> ChannelLayout {
        self.layout
    }

    /// 100ms observerへ公開済みの累積フレーム数（48k/engine sample time）。
    pub fn total_frames(&self) -> u64 {
        self.total_frames
    }

    /// Input frames retained below the next 100 ms observer boundary.
    ///
    /// A caller that causally primes this engine may begin a real-audio push with an already
    /// populated 10ms analysis buffer or 100ms publication buffer. Observer `total_frames` counts
    /// the completed 100ms slot, including that prefix; this is the bridge to the callback offset.
    pub(crate) fn pending_frames(&self) -> u64 {
        ((self.publish_buf.len() + self.accum.len()) / self.n_channels) as u64
    }

    /// reset以降の10ms cadence Maximum Momentary Loudness。UI current値とは独立。
    pub fn max_lufs_m(&self) -> Option<f64> {
        self.max_lufs_m
    }

    /// reset以降の10ms cadence Maximum Short-term Loudness。UI current値とは独立。
    pub fn max_lufs_s(&self) -> Option<f64> {
        self.max_lufs_s
    }

    /// インターリーブ f64 サンプルを受け取り、100ms チャンクが揃うたびに
    /// MeasureResult を返す。チャンク未満の場合は None を返す。
    pub fn push(&mut self, samples: &[f64]) -> Option<MeasureResult> {
        self.push_observed(samples, |_, _, _| {})
    }

    /// `push()` と同じ処理を行い、100ms チャンクごとの結果を observer に渡す。
    ///
    /// Offline bounce では 1 回の drain で複数 100ms チャンクが処理されるため、最後の
    /// 1 件だけでなく中間結果も Record TRACE に渡す。observer の第 3 引数は、
    /// その結果を生成した 100ms 分の interleaved input samples。
    pub fn push_observed(
        &mut self,
        samples: &[f64],
        mut observe: impl FnMut(u64, &MeasureResult, &[f64]),
    ) -> Option<MeasureResult> {
        self.push_observed_internal(
            samples,
            MeterClockStart::unknown(),
            false,
            |frames, result, observed, _, _| observe(frames, result, observed),
            |_| {},
        )
    }

    fn update_loudness_maxima(&mut self) {
        if !metric_rate_supported(self.ebu.rate(), RateMetric::Loudness) {
            return;
        }
        let momentary = self
            .ebu
            .loudness_momentary_cached()
            .ok()
            .filter(|value| value.is_finite() && *value > LUFS_VALID_FLOOR_LUFS);
        let shortterm = self
            .ebu
            .loudness_shortterm_cached()
            .ok()
            .filter(|value| value.is_finite() && *value > LUFS_VALID_FLOOR_LUFS);
        if self.meter_gap_ready(4) {
            self.max_lufs_m = maximum(self.max_lufs_m, momentary);
        }
        if self.meter_gap_ready(30) {
            self.max_lufs_s = maximum(self.max_lufs_s, shortterm);
        }
    }

    /// Record セッション終了時に呼び、ebur128 から LUFS-I / LRA / max TP を抽出（B-043）。
    ///
    /// - LUFS-I: `loudness_global()` の結果。最初のゲートは400 ms、以後100 ms刻み。無信号等で有効なゲートがなければ `None`。
    /// - LRA: `loudness_range()` の結果（60s 以上の素材が推奨）
    /// - max_true_peak: 全チャンネル `true_peak(ch)` の linear running max を 20·log10 dB 化
    ///   = tp_session_max（`compute()` の `MeasureResult.tp_session_max` と同一定義）
    ///
    /// いずれも `is_finite()` でないものは `None` にして返す。
    /// 3層隔離: 呼ぶのは Measure Thread のみ。IO Thread からは直接呼ばない。
    pub fn finalize(&self) -> SessionSummary {
        let lufs_i = metric_rate_supported(self.ebu.rate(), RateMetric::Loudness)
            .then(|| self.ebu.loudness_global().ok().filter(|v| v.is_finite()))
            .flatten();
        let lra = metric_rate_supported(self.ebu.rate(), RateMetric::Loudness)
            .then(|| {
                self.ebu
                    .has_loudness_range()
                    .then(|| self.ebu.loudness_range().ok())
            })
            .flatten()
            .flatten()
            .filter(|v| v.is_finite());
        let max_true_peak = self.session_true_peak_dbtp();
        SessionSummary {
            lufs_i,
            lra,
            max_true_peak,
            layout: Some(self.layout),
        }
    }

    /// init（reset）以降の inter-sample running max（dBTP）= tp_session_max。
    /// `ebu.true_peak(ch)`（linear running max）を全 ch 最大化して 20·log10 で dBTP 化。
    /// DSP（4× oversample inter-sample 検出）は ebur128 内部で不変（B-074 は窓・露出のみ変更）。
    fn session_true_peak_dbtp(&self) -> Option<f64> {
        if !true_peak_rate_supported(self.ebu.rate()) {
            return None;
        }
        let max_tp_lin = (0..self.n_channels as u32)
            .filter_map(|ch| self.ebu.true_peak(ch).ok())
            .filter(|v| v.is_finite())
            .fold(None::<f64>, |acc, v| Some(acc.map_or(v, |a| a.max(v))));

        // B-205: 線形ピーク>0 を dBTP 化し、サブサイレンス・フロア未満は無信号扱い（None → ---）。
        max_tp_lin
            .filter(|v| *v > 0.0)
            .map(|v| 20.0 * v.log10())
            .filter(|db| *db > TP_VALID_FLOOR_DBTP)
    }
}

#[path = "engine_readout.rs"]
mod readout;

#[path = "engine_session_summary.rs"]
mod session_summary;

#[path = "denormal_flush.rs"]
pub(crate) mod denormal_flush;

#[cfg(test)]
#[path = "engine_tests.rs"]
mod tests;

#[cfg(test)]
#[path = "engine_channel_map_tests.rs"]
mod channel_map_tests;

#[cfg(test)]
#[path = "psr_engine_tests.rs"]
mod psr_engine_tests;

#[cfg(test)]
#[path = "engine_range_tests.rs"]
mod engine_range_tests;
