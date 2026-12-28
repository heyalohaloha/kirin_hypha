//! `KirinMeterSession` の C ABI 定義。
//!
//! 追加は必ず末尾へ行う。既存フィールドの offset を動かさないことが互換の条件であり、
//! `meter_session_abi_tests.rs` の offset 表と JUCE 側の `static_assert` が同時に守っている。
//!
//! B-958 で入力チャンネル配列を `[2]` から `[MAX_ABI_CHANNELS]` へ広げた。これは追加ではなく
//! 既存 offset の移動なので、旧 staticlib と新ヘッダの組合せは全フィールドがずれる。検出は
//! `kirin_hypha_abi_contract` と `KIRIN_OBSERVATORY_FRAME_VERSION` が担う。
//!
//! `channels` がスロットの有効範囲である。`channels` 以降は測定を持たない。

use kirin_measure::channel_layout::MAX_ABI_CHANNELS;

use crate::{KIRIN_MONO_SUM_BAND_COUNT, KIRIN_STEREO_FIELD_BINS};

pub const KIRIN_METER_RUN_EXTRAS: usize = kirin_measure::meter_session::METER_RUN_EXTRA_CAPACITY;

/// RUN の 1 行へ足す、点の合計に入らない分。
#[repr(C)]
#[derive(Clone, Copy)]
pub struct KirinMeterRunExtra {
    pub run_id: u64,
    /// 停止の前の端の True Peak（dBTP）。値なしは NaN。
    pub true_peak_dbtp: f64,
    pub clip_events: [u32; MAX_ABI_CHANNELS],
}

/// Recordから独立した常設メーター。current/session値は同じ`observed_frames`境界、値なしはNaN。
#[repr(C)]
pub struct KirinMeterSession {
    pub generation: u64,
    pub active_frames: u64,
    pub observed_frames: u64,
    pub sample_rate: u32,
    pub state: u8,
    /// [0]: 現在の再生区間に完成した観測がある（1）。停止・再開で0に戻る。[1..]は0。
    pub reserved: [u8; 3],
    pub lufs_m: f64,
    pub lufs_s: f64,
    pub lufs_i: f64,
    pub lra: f64,
    pub true_peak: f64,
    pub max_true_peak: f64,
    pub plr: f64,
    /// 有効スロット数。0..=`MAX_ABI_CHANNELS`。以降のスロットは測定を持たない。
    pub channels: u8,
    pub balance_state: u8,
    pub channel_clip_latched: [u8; MAX_ABI_CHANNELS],
    pub stereo_reserved: [u8; 6],
    pub sample_peak_dbfs: [f64; MAX_ABI_CHANNELS],
    pub sample_peak_hold_dbfs: [f64; MAX_ABI_CHANNELS],
    pub channel_true_peak_dbtp: [f64; MAX_ABI_CHANNELS],
    pub channel_max_true_peak_dbtp: [f64; MAX_ABI_CHANNELS],
    pub clip_events: [u64; MAX_ABI_CHANNELS],
    pub balance_db: f64,
    pub correlation: f64,
    pub field_size: u8,
    pub field_observation_count: u8,
    pub field_reserved: [u8; 6],
    pub field_density: [u8; KIRIN_STEREO_FIELD_BINS],
    /// EBU Mode Maximum Momentary through `observed_frames`; append-only ABI field.
    pub max_lufs_m: f64,
    /// Full-wave average, sine-calibrated, over the latest exact 300 ms.
    pub channel_vu_dbfs: [f64; MAX_ABI_CHANNELS],
    /// Per-channel ITU-R BS.1770 True Peak of the latest exact 100 ms observation.
    pub channel_instant_true_peak_dbtp: [f64; MAX_ABI_CHANNELS],
    /// 0 when MONO is unavailable, `KIRIN_MONO_SUM_BAND_COUNT` when it is. A flag, not a variable
    /// band count; append-only ABI field.
    pub mono_sum_band_count: u8,
    pub mono_sum_reserved: [u8; 3],
    /// Bands under this frequency hold fewer than three cycles in one observation.
    ///
    /// This is the observation layout's boundary, not a property of what the latest observation
    /// held, so it stays valid while `mono_sum_band_count` is 0 and a held display keeps its
    /// marking. It is 0 only before the first stereo observation has established a layout.
    pub mono_sum_approximate_below_hz: f32,
    /// How much of each third-octave band survives the mono sum. NaN is a band with nothing to
    /// measure, never a band that reads 0 dB.
    pub mono_sum_db: [f32; KIRIN_MONO_SUM_BAND_COUNT],
    /// どのチャンネルがどのスロットかを、index ではなく役割で言う（D-5）。`channels` 未満は
    /// `ChannelRole` の ABI コード、以降は `CHANNEL_ROLE_NONE_ABI`。
    pub channel_positions: [u8; MAX_ABI_CHANNELS],
    /// `LayoutId` の ABI コード。0 = 不明で、レイアウトではない。
    pub layout_id: u8,
    pub layout_reserved: [u8; 7],
    /// 測定区間。engine が別の layout / sample rate で作られるたびに進む識別子であり、時刻ではない。
    pub measurement_epoch: u64,
    /// 曲の PSR：reset からの最も大きい S の同じ3秒窓の最大True Peak − S。曲全体で 1 つ、一番大きい所で読む。
    /// 値なしは NaN。末尾への追加（ABI 8）。
    pub song_psr: f64,
    /// 停止の前の端で、まだ観測していない頭打ちの回数（ABI 9）。表示で `clip_events` に足す。
    pub tail_clip_events: [u64; MAX_ABI_CHANNELS],
    /// RUN の行に足す分（古い順。`run_id` が 0 は空き）。`clip_events` と履歴の点は変えない。
    pub run_extras: [KirinMeterRunExtra; KIRIN_METER_RUN_EXTRAS],
}
