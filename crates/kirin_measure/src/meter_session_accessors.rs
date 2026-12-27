//! Readable session layout and explicit peak/clip hold accessors.
use super::*;
use crate::channel_layout::ChannelRole;

impl MeterSession {
    /// Clears the user-resettable Hybrid VU TP maximum and Clip latch without changing the
    /// Meter Session, its history, or Record/Record-independent cumulative facts.
    pub fn clear_peak_clip_holds(&mut self) {
        self.stereo.clear_peak_clip_holds();
    }

    /// この session が実際に測っている配置。比較の相手が同じ map で測ったかを確かめる側が読む
    /// （`MeterDeltaHistoryExchange`）。チャンネル数から推測させないための accessor である。
    pub fn layout(&self) -> ChannelLayout {
        self.layout
    }

    /// Channel count, left and right index (stereo only) and sample rate of the input.
    pub(crate) fn stereo_input(&self) -> (usize, Option<(usize, usize)>, u32) {
        let pair = (self.n_channels == 2)
            .then(|| {
                self.layout
                    .index_of(ChannelRole::Left)
                    .zip(self.layout.index_of(ChannelRole::Right))
            })
            .flatten();
        (self.n_channels, pair, self.sample_rate)
    }
}
